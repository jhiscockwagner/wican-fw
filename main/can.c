/*
 * This file is part of the WiCAN project.
 *
 * Copyright (C) 2022  Meatpi Electronics.
 * Written by Ali Slim <ali@meatpi.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include  "freertos/queue.h"
#include "freertos/event_groups.h"
#include "esp_wifi.h"
#include "esp_system.h"
#include "esp_event.h"
#include "nvs_flash.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include <string.h>
#include "comm_server.h"
#include "lwip/sockets.h"
#include "can.h"
#include "can_backend.h"
#include "esp_timer.h"
#include "hw_config.h"

static EventGroupHandle_t s_can_event_group = NULL;
#define CAN_ENABLE_BIT 		BIT0

#define TAG 		__func__
enum bus_state
{
    OFF_BUS = 0,
    ON_BUS = 1,
	END_BUS
};
/* Nominal bitrates in bit/s, indexed by CAN_5K ... CAN_1000K (CAN_AUTO falls back to 500k) */
static const uint32_t can_bitrate_bps[] = {
	5000, 10000, 20000, 25000, 50000, 100000, 125000, 250000, 500000, 800000, 1000000, 500000
};

//static EventGroupHandle_t s_can_event_group;
//
static TimerHandle_t xCAN_EN_Timer;
//static uint8_t silent = 0;
//static uint8_t auto_retransmit = 0;
static uint8_t datarate = CAN_500K;
//static uint8_t bus_state = OFF_BUS;
// static uint32_t mask = 0xFFFFFFFF;
// static uint32_t filter = 0;
static volatile uint32_t last_rx_ms = 0;	// esp_timer based, only valid if last_rx_valid
static volatile bool last_rx_valid = false;
static can_cfg_t can_cfg = {.bus_state = END_BUS, .auto_bitrate = 0, .auto_tx = 1, .mask = 0xFFFFFFFF, .filter = 0};

//block tx/rx
void can_block(void)
{
	xEventGroupClearBits(s_can_event_group, CAN_ENABLE_BIT);

	if( xTimerIsTimerActive( xCAN_EN_Timer ) != pdFALSE )
	{
		xTimerReset( xCAN_EN_Timer, 0 );
		xTimerStop(xCAN_EN_Timer, 0);
	}
	vTaskDelay(pdMS_TO_TICKS(1));//wait for rx to finish
}
//unblock tx/rx
void can_unblock(void)
{
	if(can_cfg.bus_state == ON_BUS)
	{
		return;
	}

	if( xTimerIsTimerActive( xCAN_EN_Timer ) == pdFALSE )
	{
		xTimerStart( xCAN_EN_Timer, 0 );
	}
	else
	{
		xTimerReset( xCAN_EN_Timer, 0 );
	}
}


void can_enable(void)
{
	if(can_cfg.bus_state == ON_BUS)
	{
		return;
	}
	
	can_backend_cfg_t bcfg = {
		.bitrate_idx = datarate,
		.bitrate_bps = can_bitrate_bps[datarate],
		.silent = can_cfg.silent,
		.loopback = can_cfg.loopback,
		.auto_tx = can_cfg.auto_tx,
		.filter = can_cfg.filter,
		.mask = can_cfg.mask,
	};

	ESP_ERROR_CHECK(can_backend_start(&bcfg));
	last_rx_valid = false;
	can_unblock();
	can_cfg.bus_state = ON_BUS;
#ifdef CAN_STDBY_GPIO_NUM
	gpio_set_level(CAN_STDBY_GPIO_NUM, 0);
#endif
}

void can_disable(void)
{
	if(can_cfg.bus_state == OFF_BUS)
	{
		return;
	}
	else if(can_cfg.bus_state == ON_BUS)
	{
#ifdef CAN_STDBY_GPIO_NUM
		gpio_set_level(CAN_STDBY_GPIO_NUM, 1);
#endif
		can_block();
		can_backend_stop();
		can_cfg.bus_state = OFF_BUS;
	}
}

void can_set_silent(uint8_t flag)
{
	if(can_cfg.bus_state == ON_BUS)
	{
		return;
	}

	can_cfg.silent = flag;
}
void can_set_loopback(uint8_t flag)
{
	if(can_cfg.bus_state == ON_BUS)
	{
		return;
	}

	can_cfg.loopback = flag;
}

uint8_t can_is_silent(void)
{
	return can_cfg.silent;
}
void can_set_auto_retransmit(uint8_t flag)
{
	if(can_cfg.bus_state == ON_BUS)
	{
		return;
	}

	can_cfg.auto_tx = flag;
}

void can_set_filter(uint32_t f)
{
	if(can_cfg.bus_state == ON_BUS)
	{
		return;
	}

	can_cfg.filter = f;
}

void can_set_mask(uint32_t m)
{
	if(can_cfg.bus_state == ON_BUS)
	{
		return;
	}
	can_cfg.mask = m;
}

void can_set_bitrate(uint8_t rate)
{
	if(can_cfg.bus_state == ON_BUS || can_cfg.auto_bitrate)
	{
		return;
	}
	datarate = rate;
}
uint8_t can_get_bitrate(void)
{
	return datarate;
}
static void vCAN_EN_Callback( TimerHandle_t xTimer )
{
	xEventGroupSetBits(s_can_event_group, CAN_ENABLE_BIT);
}
void can_init(uint8_t bitrate)
{
	if(s_can_event_group == NULL)
	{
		s_can_event_group = xEventGroupCreate();
		xCAN_EN_Timer= xTimerCreate
						   ( /* Just a text name, not used by the RTOS
							 kernel. */
							 "CANTimer",
							 /* The timer period in ticks, must be
							 greater than 0. */
							 pdMS_TO_TICKS(10),
							 /* The timers will auto-reload themselves
							 when they expire. */
							 pdFALSE,
							 /* The ID is used to store a count of the
							 number of times the timer has expired, which
							 is initialised to 0. */
							 ( void * ) 0,
							 /* Each timer calls the same callback when
							 it expires. */
							 vCAN_EN_Callback
						   );
	}
	if( xTimerIsTimerActive( xCAN_EN_Timer ) != pdFALSE )
	{
		xTimerStop( xCAN_EN_Timer, 0 );
	}

	can_cfg.auto_bitrate = 0;

	if(bitrate == CAN_AUTO)
	{
		bitrate = CAN_500K;
		// can_cfg.auto_bitrate = 1;
		// can_cfg.bus_state = OFF_BUS;
		// can_set_bitrate(CAN_100K);
	}
}


esp_err_t can_receive(can_frame_t *message, TickType_t ticks_to_wait)
{
	esp_err_t ret;
	static uint32_t rx_error;
	static uint8_t store_silent_flag = 0;
	static uint8_t bitrate_found = 1;

	xEventGroupWaitBits(s_can_event_group,
							CAN_ENABLE_BIT,
							pdFALSE,
							pdFALSE,
							portMAX_DELAY);

	// if(can_cfg.auto_bitrate)
	// {
	// 	ret = twai_receive(message, 0);

	// 	if(ret == ESP_OK)
	// 	{
	// 		rx_error = 0;
	// 		bitrate_found = 1;
	// 		if(bitrate_found == 0)
	// 		{
	// 			bitrate_found = 1;
	// 			if(store_silent_flag != can_cfg.silent)
	// 			{
	// 				can_cfg.silent = store_silent_flag;
	// 				can_disable();
	// 				can_enable();
	// 			}
	// 		}
	// 	}
	// 	else
	// 	{
	// 		rx_error++;
	// 		if(bitrate_found == 1)
	// 		{
	// 			bitrate_found = 0;
	// 			store_silent_flag = can_cfg.silent;
	// 		}

	// 		if(rx_error >=120)
	// 		{
	// 			ESP_LOGW(TAG, "try differnt baudrate");
	// 			rx_error = 0;

	// 			can_disable();
	// 			can_cfg.silent = 1;
	// 			datarate++;
	// 			datarate %= (CAN_1000K+1);
	// 			can_enable();
	// 		}
	// 	}
	// 	return ret;
	// }
	// else
	{
		ret = can_backend_receive(message, ticks_to_wait);
		if(ret == ESP_OK)
		{
			last_rx_ms = (uint32_t)(esp_timer_get_time() / 1000);
			last_rx_valid = true;
		}
		return ret;
	}
}

esp_err_t can_send(can_frame_t *message, TickType_t ticks_to_wait)
{
//	xEventGroupWaitBits(s_can_event_group,
//							CAN_ENABLE_BIT,
//							pdFALSE,
//							pdFALSE,
//							portMAX_DELAY);
	EventBits_t uxBits = xEventGroupGetBits(s_can_event_group);

	if(uxBits & CAN_ENABLE_BIT)
	{
		return can_backend_transmit(message, ticks_to_wait);
	}
	else return ESP_ERR_INVALID_STATE;
}

bool can_is_enabled(void)
{
	if(can_cfg.bus_state == ON_BUS)
	{
		return true;
	}
	else return false;
//	EventBits_t uxBits = xEventGroupGetBits(s_can_event_group);
//	return (uxBits & CAN_ENABLE_BIT);
}

void can_flush_rx(void)
{
    if (can_cfg.bus_state == ON_BUS) 
	{
        can_backend_flush_rx();
    }
}


uint32_t can_msgs_to_rx(void)
{
	return can_backend_msgs_to_rx();
}

int64_t can_get_ms_since_last_frame(void)
{
	if(!last_rx_valid)
	{
		return -1;
	}
	return (uint32_t)((uint32_t)(esp_timer_get_time() / 1000) - last_rx_ms);
}

uint8_t can_get_error_state(void)
{
	if(can_cfg.bus_state != ON_BUS)
	{
		return CAN_ERR_STATE_UNKNOWN;
	}
	return can_backend_get_error_state();
}

uint32_t can_get_bitrate_bps(void)
{
	return can_bitrate_bps[datarate];
}
