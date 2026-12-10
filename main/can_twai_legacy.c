/*
 * This file is part of the WiCAN project.
 *
 * Copyright (C) 2022  Meatpi Electronics.
 * Written by Ali Slim <ali@meatpi.com>
 *
 * Legacy TWAI backend (ESP32-C3 / ESP32-S3, classic CAN only). This is the
 * original driver code that used to live in can.c, moved out unchanged.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "can_backend.h"

#if !CAN_BACKEND_ONCHIP

#include "driver/twai.h"
#include "hw_config.h"

static const twai_timing_config_t twai_timing_config[] = {
	{.brp = 800, .tseg_1 = 15, .tseg_2 = 4, .sjw = 3, .triple_sampling = false},
	{.brp = 400, .tseg_1 = 15, .tseg_2 = 4, .sjw = 3, .triple_sampling = false},
	{.brp = 200, .tseg_1 = 15, .tseg_2 = 4, .sjw = 3, .triple_sampling = false},
	{.brp = 128, .tseg_1 = 16, .tseg_2 = 8, .sjw = 3, .triple_sampling = false},
	{.brp = 80, .tseg_1 = 15, .tseg_2 = 4, .sjw = 3, .triple_sampling = false},
	{.brp = 40, .tseg_1 = 15, .tseg_2 = 4, .sjw = 3, .triple_sampling = false},
	{.brp = 32, .tseg_1 = 15, .tseg_2 = 4, .sjw = 3, .triple_sampling = false},
	{.brp = 16, .tseg_1 = 15, .tseg_2 = 4, .sjw = 3, .triple_sampling = false},
	{.brp = 8, .tseg_1 = 15, .tseg_2 = 4, .sjw = 3, .triple_sampling = false},
	{.brp = 4, .tseg_1 = 16, .tseg_2 = 8, .sjw = 3, .triple_sampling = false},
	{.brp = 4, .tseg_1 = 15, .tseg_2 = 4, .sjw = 3, .triple_sampling = false}
};

static const twai_general_config_t g_config_normal = TWAI_GENERAL_CONFIG_DEFAULT(TX_GPIO_NUM, RX_GPIO_NUM, TWAI_MODE_NORMAL);
static const twai_general_config_t g_config_silent = TWAI_GENERAL_CONFIG_DEFAULT(TX_GPIO_NUM, RX_GPIO_NUM, TWAI_MODE_LISTEN_ONLY);

static twai_filter_config_t f_config = TWAI_FILTER_CONFIG_ACCEPT_ALL();

esp_err_t can_backend_start(const can_backend_cfg_t *cfg)
{
	const twai_timing_config_t *t_config = &twai_timing_config[cfg->bitrate_idx];

	f_config.acceptance_code = cfg->filter;
	f_config.acceptance_mask = cfg->mask;
	f_config.single_filter = 1;

	if(cfg->silent)
	{
		ESP_ERROR_CHECK(twai_driver_install(&g_config_silent, t_config, &f_config));
	}
	else
	{
		ESP_ERROR_CHECK(twai_driver_install(&g_config_normal, t_config, &f_config));
	}

	ESP_ERROR_CHECK(twai_start());
	twai_clear_receive_queue();
	return ESP_OK;
}

void can_backend_stop(void)
{
	twai_stop();
	twai_driver_uninstall();
}

esp_err_t can_backend_receive(can_frame_t *frame, TickType_t ticks_to_wait)
{
	return twai_receive(frame, ticks_to_wait);
}

esp_err_t can_backend_transmit(const can_frame_t *frame, TickType_t ticks_to_wait)
{
	return twai_transmit(frame, ticks_to_wait);
}

void can_backend_flush_rx(void)
{
	twai_clear_receive_queue();
}

uint32_t can_backend_msgs_to_rx(void)
{
	twai_status_info_t status_info;

	twai_get_status_info(&status_info);

	return status_info.msgs_to_rx;
}

uint8_t can_backend_get_error_state(void)
{
	twai_status_info_t status_info;

	if(twai_get_status_info(&status_info) != ESP_OK)
	{
		return CAN_ERR_STATE_UNKNOWN;
	}

	switch(status_info.state)
	{
		case TWAI_STATE_BUS_OFF:
		case TWAI_STATE_RECOVERING:
			return CAN_ERR_STATE_BUS_OFF;
		case TWAI_STATE_RUNNING:
			if(status_info.tx_error_counter >= 128 || status_info.rx_error_counter >= 128)
			{
				return CAN_ERR_STATE_PASSIVE;
			}
			if(status_info.tx_error_counter >= 96 || status_info.rx_error_counter >= 96)
			{
				return CAN_ERR_STATE_WARNING;
			}
			return CAN_ERR_STATE_ACTIVE;
		default:
			return CAN_ERR_STATE_UNKNOWN;
	}
}

#endif /* !CAN_BACKEND_ONCHIP */
