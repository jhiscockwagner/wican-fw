/*
 * SSD1306 128x64 I2C status display, see oled_display.h.
 *
 * Layout: 8 text rows (= SSD1306 pages) of 21 characters (6 px cell, 5x7 font).
 *
 *   WiCAN Up 1d 02:13:45
 *   AP ON  clients 2
 *   STA 192.168.100.100
 *   RSSI -61dBm Vin 12.6V
 *   CAN OK 500k
 *   Last frame 3s
 *   MQTT OK
 *   Last push 4s
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */
#include "oled_display.h"
#include "hw_config.h"

#ifdef OLED_I2C_SDA_GPIO

#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_app_desc.h"
#include "can.h"
#include "can_backend.h"
#include "config_server.h"
#include "dev_status.h"
#include "mqtt.h"
#include "sleep_mode.h"
#include "oled_font5x7.h"

#define OLED_TAG			"oled"

#ifndef OLED_I2C_ADDR
#define OLED_I2C_ADDR		0x3C
#endif
#define OLED_I2C_FREQ_HZ	400000
#define OLED_I2C_TIMEOUT_MS	100

#define OLED_WIDTH			128
#define OLED_PAGES			8
#define OLED_CHAR_W			6
#define OLED_COLS			(OLED_WIDTH / OLED_CHAR_W)	/* 21 */
#define OLED_CONTRAST		0x7F

#define OLED_UPDATE_MS		500
#define OLED_PROBE_RETRY_MS	10000
#define OLED_SPLASH_MS		2000
#define OLED_MAX_FAILURES	3
/* a frame newer than this counts as "CAN traffic present" */
#define OLED_CAN_ACTIVE_MS	5000

static i2c_master_bus_handle_t s_bus = NULL;
static i2c_master_dev_handle_t s_dev = NULL;
static SemaphoreHandle_t s_lock = NULL;
static TaskHandle_t s_task = NULL;

static uint8_t s_fb[OLED_PAGES][OLED_WIDTH];		/* what we want on the panel */
static uint8_t s_sent[OLED_PAGES][OLED_WIDTH];		/* what the panel currently shows */
static bool s_sent_valid = false;
static bool s_present = false;
static bool s_powered = false;
static uint8_t s_failures = 0;

/* ------------------------------------------------------------------------- */
/* Low level SSD1306                                                          */
/* ------------------------------------------------------------------------- */

static esp_err_t oled_write(uint8_t control, const uint8_t *data, size_t len)
{
	static uint8_t buf[1 + OLED_WIDTH];

	if(len > OLED_WIDTH)
	{
		return ESP_ERR_INVALID_SIZE;
	}
	buf[0] = control;
	memcpy(&buf[1], data, len);

	esp_err_t ret = i2c_master_transmit(s_dev, buf, len + 1, OLED_I2C_TIMEOUT_MS);
	if(ret == ESP_OK)
	{
		s_failures = 0;
	}
	else if(s_failures < 0xFF)
	{
		s_failures++;
	}
	return ret;
}

static esp_err_t oled_cmds(const uint8_t *cmds, size_t len)
{
	return oled_write(0x00, cmds, len);		/* control byte 0x00: command stream */
}

static esp_err_t oled_hw_init(void)
{
	static const uint8_t init_seq[] = {
		0xAE,				/* display off */
		0xD5, 0x80,			/* clock divide / oscillator */
		0xA8, 0x3F,			/* multiplex 1/64 */
		0xD3, 0x00,			/* display offset */
		0x40,				/* start line 0 */
		0x8D, 0x14,			/* charge pump on */
		0x20, 0x00,			/* horizontal addressing mode */
		0xA1,				/* segment remap (column 127 = SEG0) */
		0xC8,				/* COM scan direction remapped */
		0xDA, 0x12,			/* COM pins: alternative, no left/right remap */
		0x81, OLED_CONTRAST,
		0xD9, 0xF1,			/* pre-charge */
		0xDB, 0x40,			/* VCOMH deselect */
		0xA4,				/* follow RAM content */
		0xA6,				/* normal (not inverted) */
		0xAF,				/* display on */
	};

	return oled_cmds(init_seq, sizeof(init_seq));
}

static esp_err_t oled_hw_off(void)
{
	static const uint8_t off_seq[] = {
		0xAE,				/* display off */
		0x8D, 0x10,			/* charge pump off, ~0 uA */
	};

	return oled_cmds(off_seq, sizeof(off_seq));
}

/* Send the changed pages of the framebuffer to the panel. */
static esp_err_t oled_flush(void)
{
	for(uint8_t page = 0; page < OLED_PAGES; page++)
	{
		if(s_sent_valid && memcmp(s_fb[page], s_sent[page], OLED_WIDTH) == 0)
		{
			continue;
		}

		const uint8_t pos[] = { 0xB0 | page, 0x00, 0x10 };	/* page, column 0 (low / high nibble) */
		esp_err_t ret = oled_cmds(pos, sizeof(pos));
		if(ret == ESP_OK)
		{
			ret = oled_write(0x40, s_fb[page], OLED_WIDTH);		/* control byte 0x40: display data */
		}
		if(ret != ESP_OK)
		{
			s_sent_valid = false;
			return ret;
		}
		memcpy(s_sent[page], s_fb[page], OLED_WIDTH);
	}
	s_sent_valid = true;
	return ESP_OK;
}

/* ------------------------------------------------------------------------- */
/* Text rendering                                                             */
/* ------------------------------------------------------------------------- */

static void fb_clear(void)
{
	memset(s_fb, 0, sizeof(s_fb));
}

/* Draw a string on text row `row` (0..7), starting at column `col`, clipped at the right edge. */
static void fb_text(uint8_t row, uint8_t col, const char *str)
{
	if(row >= OLED_PAGES)
	{
		return;
	}
	for(; *str != '\0' && col < OLED_COLS; str++, col++)
	{
		uint8_t c = (uint8_t)*str;
		if(c < OLED_FONT_FIRST_CHAR || c > OLED_FONT_LAST_CHAR)
		{
			c = '?';
		}
		memcpy(&s_fb[row][col * OLED_CHAR_W], oled_font5x7[c - OLED_FONT_FIRST_CHAR], OLED_FONT_WIDTH);
		s_fb[row][col * OLED_CHAR_W + OLED_FONT_WIDTH] = 0x00;
	}
}

static void fb_text_centered(uint8_t row, const char *str)
{
	size_t len = strlen(str);
	fb_text(row, len >= OLED_COLS ? 0 : (uint8_t)((OLED_COLS - len) / 2), str);
}

/* ------------------------------------------------------------------------- */
/* Status gathering                                                           */
/* ------------------------------------------------------------------------- */

/* Compact age: "never", "<1s", "42s", "3m05s", "2h10m", "4d". */
static void format_age(char *buf, size_t len, int64_t ms)
{
	if(ms < 0)
	{
		snprintf(buf, len, "never");
		return;
	}

	uint32_t s = (uint32_t)(ms / 1000);
	if(s == 0)
	{
		snprintf(buf, len, "<1s");
	}
	else if(s < 60)
	{
		snprintf(buf, len, "%lus", (unsigned long)s);
	}
	else if(s < 3600)
	{
		snprintf(buf, len, "%lum%02lus", (unsigned long)(s / 60), (unsigned long)(s % 60));
	}
	else if(s < 86400)
	{
		snprintf(buf, len, "%luh%02lum", (unsigned long)(s / 3600), (unsigned long)((s % 3600) / 60));
	}
	else
	{
		snprintf(buf, len, "%lud", (unsigned long)(s / 86400));
	}
}

static void draw_status(void)
{
	char line[64];
	char tmp[24];

	fb_clear();

	/* Row 0: title + uptime */
	dev_status_format_uptime(tmp, sizeof(tmp));
	snprintf(line, sizeof(line), "WiCAN Up %s", tmp);
	fb_text(0, 0, line);

	/* Rows 1..3: Wi-Fi */
	wifi_mode_t mode = WIFI_MODE_NULL;
	bool wifi_ok = (esp_wifi_get_mode(&mode) == ESP_OK);

	bool ap_on = false;
	int ap_clients = 0;
	if(wifi_ok && (mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA))
	{
		wifi_sta_list_t list;
		if(esp_wifi_ap_get_sta_list(&list) == ESP_OK)	/* fails while the Wi-Fi driver is stopped */
		{
			ap_on = true;
			ap_clients = list.num;
		}
	}
	if(ap_on)
	{
		snprintf(line, sizeof(line), "AP ON  clients %d", ap_clients);
	}
	else
	{
		snprintf(line, sizeof(line), "AP OFF");
	}
	fb_text(1, 0, line);

	bool sta_enabled = wifi_ok && (mode == WIFI_MODE_STA || mode == WIFI_MODE_APSTA);
	bool sta_up = false;
	int rssi = 0;
	if(sta_enabled && dev_status_is_wifi_connected())
	{
		esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
		esp_netif_ip_info_t ip;
		if(netif != NULL && esp_netif_get_ip_info(netif, &ip) == ESP_OK && ip.ip.addr != 0)
		{
			sta_up = true;
			snprintf(line, sizeof(line), "STA " IPSTR, IP2STR(&ip.ip));
			wifi_ap_record_t ap_info;
			if(esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK)
			{
				rssi = ap_info.rssi;
			}
			else
			{
				rssi = 0;
			}
		}
	}
	if(!sta_up)
	{
		snprintf(line, sizeof(line), sta_enabled ? "STA connecting..." : "STA off");
	}
	fb_text(2, 0, line);

	/* Row 3: RSSI + input voltage */
	char rssi_str[16];
	if(sta_up && rssi != 0)
	{
		snprintf(rssi_str, sizeof(rssi_str), "RSSI %ddBm", rssi);
	}
	else
	{
		snprintf(rssi_str, sizeof(rssi_str), "RSSI --");
	}
	float vin = 0;
	char vin_str[16];
	if(sleep_mode_get_voltage(&vin) == 1 && vin > 0)
	{
		snprintf(vin_str, sizeof(vin_str), "Vin %.1fV", vin);
	}
	else
	{
		snprintf(vin_str, sizeof(vin_str), "Vin --");
	}
	snprintf(line, sizeof(line), "%-11s %s", rssi_str, vin_str);
	fb_text(3, 0, line);

	/* Rows 4..5: CAN */
	int64_t frame_age = can_get_ms_since_last_frame();
	const char *can_state;
	if(!can_is_enabled())
	{
		can_state = "OFF";
	}
	else
	{
		switch(can_get_error_state())
		{
			case CAN_ERR_STATE_BUS_OFF:		can_state = "BUS-OFF"; break;
			case CAN_ERR_STATE_PASSIVE:		can_state = "ERR-PASSIVE"; break;
			case CAN_ERR_STATE_WARNING:		can_state = "ERR-WARN"; break;
			default:
				can_state = (frame_age >= 0 && frame_age < OLED_CAN_ACTIVE_MS) ? "OK" : "IDLE";
				break;
		}
	}
	if(can_is_enabled())
	{
		snprintf(line, sizeof(line), "CAN %s %luk", can_state, (unsigned long)(can_get_bitrate_bps() / 1000));
	}
	else
	{
		snprintf(line, sizeof(line), "CAN %s", can_state);
	}
	fb_text(4, 0, line);

	format_age(tmp, sizeof(tmp), frame_age);
	snprintf(line, sizeof(line), "Last frame %s", tmp);
	fb_text(5, 0, line);

	/* Rows 6..7: MQTT */
	const char *mqtt_state;
	if(!config_server_mqtt_en_config())
	{
		mqtt_state = "OFF";
	}
	else
	{
		mqtt_state = mqtt_connected() ? "OK" : "DISCONNECTED";
	}
	snprintf(line, sizeof(line), "MQTT %s", mqtt_state);
	fb_text(6, 0, line);

	format_age(tmp, sizeof(tmp), mqtt_get_ms_since_last_publish());
	snprintf(line, sizeof(line), "Last push %s", tmp);
	fb_text(7, 0, line);
}

static void draw_splash(void)
{
	char line[64];
	const esp_app_desc_t *desc = esp_app_get_description();

	fb_clear();
	fb_text_centered(2, "WiCAN");
	snprintf(line, sizeof(line), "FW %s", desc != NULL ? desc->version : "?");
	fb_text_centered(4, line);
	snprintf(line, sizeof(line), "HW %s", HARDWARE_VERSION);
	fb_text_centered(5, line);
}

/* ------------------------------------------------------------------------- */
/* Task                                                                       */
/* ------------------------------------------------------------------------- */

/* All of these expect s_lock to be held. */

static void oled_mark_absent(void)
{
	ESP_LOGW(OLED_TAG, "display stopped answering, probing again in %d s", OLED_PROBE_RETRY_MS / 1000);
	s_present = false;
	s_powered = false;
	s_sent_valid = false;
	s_failures = 0;
}

static bool oled_power_on(void)
{
	if(oled_hw_init() != ESP_OK)
	{
		return false;
	}
	s_sent_valid = false;
	s_powered = true;
	return true;
}

static void oled_power_off(void)
{
	if(s_present && s_powered)
	{
		oled_hw_off();
	}
	s_powered = false;
	s_sent_valid = false;
}

static void oled_task(void *arg)
{
	bool splash_done = false;

	while(1)
	{
		/* Wait for the panel to show up on the bus. */
		if(!s_present)
		{
			if(i2c_master_probe(s_bus, OLED_I2C_ADDR, OLED_I2C_TIMEOUT_MS) == ESP_OK)
			{
				ESP_LOGI(OLED_TAG, "SSD1306 found at 0x%02X", OLED_I2C_ADDR);
				s_present = true;
				splash_done = false;
			}
			else
			{
				vTaskDelay(pdMS_TO_TICKS(OLED_PROBE_RETRY_MS));
				continue;
			}
		}

		bool want_on = dev_status_is_awake() && !dev_status_is_sleeping();

		xSemaphoreTake(s_lock, portMAX_DELAY);

		if(!want_on)
		{
			oled_power_off();
		}
		else
		{
			if(!s_powered && !oled_power_on())
			{
				oled_mark_absent();
				xSemaphoreGive(s_lock);
				continue;
			}

			if(!splash_done)
			{
				draw_splash();
				oled_flush();
				xSemaphoreGive(s_lock);
				vTaskDelay(pdMS_TO_TICKS(OLED_SPLASH_MS));
				xSemaphoreTake(s_lock, portMAX_DELAY);
				splash_done = true;
			}

			/* The splash delay can overlap a sleep request, never redraw a panel that was powered off. */
			if(s_powered)
			{
				draw_status();
				oled_flush();
			}

			if(s_failures >= OLED_MAX_FAILURES)
			{
				oled_mark_absent();
			}
		}

		xSemaphoreGive(s_lock);
		vTaskDelay(pdMS_TO_TICKS(OLED_UPDATE_MS));
	}
}

void oled_display_init(void)
{
	if(s_task != NULL)
	{
		return;
	}

	i2c_master_bus_config_t bus_cfg = {
		.i2c_port = I2C_NUM_0,
		.sda_io_num = OLED_I2C_SDA_GPIO,
		.scl_io_num = OLED_I2C_SCL_GPIO,
		.clk_source = I2C_CLK_SRC_DEFAULT,
		.glitch_ignore_cnt = 7,
		.flags.enable_internal_pullup = true,	/* most breakout boards have their own pull-ups, this is a fallback */
	};
	i2c_device_config_t dev_cfg = {
		.dev_addr_length = I2C_ADDR_BIT_LEN_7,
		.device_address = OLED_I2C_ADDR,
		.scl_speed_hz = OLED_I2C_FREQ_HZ,
	};

	s_lock = xSemaphoreCreateMutex();
	if(s_lock == NULL
	   || i2c_new_master_bus(&bus_cfg, &s_bus) != ESP_OK
	   || i2c_master_bus_add_device(s_bus, &dev_cfg, &s_dev) != ESP_OK)
	{
		ESP_LOGE(OLED_TAG, "I2C setup failed (SDA=%d SCL=%d), display disabled", OLED_I2C_SDA_GPIO, OLED_I2C_SCL_GPIO);
		return;
	}

	/* Low priority: the CAN / network tasks always win. */
	if(xTaskCreate(oled_task, "oled_task", 4096, NULL, 2, &s_task) != pdPASS)
	{
		ESP_LOGE(OLED_TAG, "unable to create display task");
		s_task = NULL;
	}
}

void oled_display_sleep(void)
{
	if(s_task == NULL)
	{
		return;
	}

	/* Taking the lock waits for a flush in flight, then the panel is switched off right away. */
	if(xSemaphoreTake(s_lock, pdMS_TO_TICKS(500)) == pdTRUE)
	{
		oled_power_off();
		xSemaphoreGive(s_lock);
	}
}

#else /* no display on this board */

void oled_display_init(void) {}
void oled_display_sleep(void) {}

#endif
