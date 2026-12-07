/*
 * This file is part of the WiCAN project.
 *
 * WS2812 status LED (WeAct ESP32-C5 CAN-FD board, GPIO27). See led_ws2812.h.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */
#include "led_ws2812.h"

#ifdef LED_WS2812_GPIO

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "led_strip.h"

#define TAG "led_ws2812"

#define LED_BRIGHTNESS		24		/* 0..255, the pixel is very bright at full scale */

#define LED_BIT_PWR			(1U << 0)
#define LED_BIT_CONNECTED	(1U << 1)
#define LED_BIT_ACTIVE		(1U << 2)

static led_strip_handle_t s_strip = NULL;
static TaskHandle_t s_task = NULL;
static volatile uint32_t s_state = 0;

static void led_render(uint32_t state)
{
	uint32_t r = (state & LED_BIT_ACTIVE) ? LED_BRIGHTNESS : 0;
	uint32_t g = (state & LED_BIT_PWR) ? LED_BRIGHTNESS : 0;
	uint32_t b = (state & LED_BIT_CONNECTED) ? LED_BRIGHTNESS : 0;

	led_strip_set_pixel(s_strip, 0, r, g, b);
	led_strip_refresh(s_strip);
}

static void led_task(void *arg)
{
	uint32_t last = 0xFFFFFFFFU;

	while(1)
	{
		ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
		uint32_t state = s_state;
		if(state != last)
		{
			last = state;
			led_render(state);
		}
		/* limit the refresh rate, the WS2812 does not need more than ~50 Hz */
		vTaskDelay(pdMS_TO_TICKS(20));
	}
}

void led_ws2812_init(void)
{
	if(s_strip != NULL)
	{
		return;
	}

	led_strip_config_t strip_cfg = {
		.strip_gpio_num = LED_WS2812_GPIO,
		.max_leds = 1,
		.led_model = LED_MODEL_WS2812,
		.color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
		.flags.invert_out = false,
	};
	led_strip_rmt_config_t rmt_cfg = {
		.clk_src = RMT_CLK_SRC_DEFAULT,
		.resolution_hz = 10 * 1000 * 1000,
		.flags.with_dma = false,
	};

	if(led_strip_new_rmt_device(&strip_cfg, &rmt_cfg, &s_strip) != ESP_OK)
	{
		ESP_LOGE(TAG, "WS2812 init failed");
		s_strip = NULL;
		return;
	}

	led_strip_clear(s_strip);
	xTaskCreate(led_task, "led_ws2812", 2048, NULL, 2, &s_task);
}

void board_led_set(int led, uint32_t level)
{
	uint32_t bit;
	bool on;

	switch(led)
	{
		case LED_VIRT_PWR:
			bit = LED_BIT_PWR;
			on = (level != 0);
			break;
		case LED_VIRT_CONNECTED:
			bit = LED_BIT_CONNECTED;
			on = (level == 0);
			break;
		case LED_VIRT_ACTIVE:
			bit = LED_BIT_ACTIVE;
			on = (level == 0);
			break;
		default:
			return;
	}

	/* callers run in different tasks: update the bit mask atomically */
	if(on)
	{
		__atomic_fetch_or(&s_state, bit, __ATOMIC_RELAXED);
	}
	else
	{
		__atomic_fetch_and(&s_state, ~bit, __ATOMIC_RELAXED);
	}

	if(s_task != NULL)
	{
		xTaskNotifyGive(s_task);
	}
}

#endif /* LED_WS2812_GPIO */
