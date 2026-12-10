/*
 * This file is part of the WiCAN project.
 *
 * CAN backend for chips with the on-chip, CAN-FD capable TWAI controller
 * (ESP32-C5, ...). Uses the node based driver (esp_twai.h / esp_twai_onchip.h)
 * because the legacy driver/twai.h API is not available on these chips.
 *
 * The node driver has no receive queue and its transmit queue only stores
 * pointers to the caller's frames, so this file provides:
 *   - an ISR fed FreeRTOS queue that recreates the blocking can_receive()
 *   - a pool of TX slots that keeps frames alive until "tx done"
 *
 * Only classic frames are exposed to the protocol handlers. The controller is
 * configured with FD data timing so it can be used on a mixed classic/FD bus;
 * CAN_ONCHIP_FORWARD_FD controls whether received FD frames are passed on.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "can_backend.h"

#if CAN_BACKEND_ONCHIP

#include <string.h>
#include "freertos/queue.h"
#include "freertos/timers.h"
#include "esp_log.h"
#include "esp_twai.h"
#include "esp_twai_onchip.h"
#include "hw_config.h"

#define TAG "can_onchip"

/* Pass received CAN-FD frames on to the consumers (they only understand <= 8 bytes). */
#ifndef CAN_ONCHIP_FORWARD_FD
#define CAN_ONCHIP_FORWARD_FD		0
#endif

#define CAN_RX_QUEUE_LEN			256
#define CAN_TX_QUEUE_DEPTH			32
#define CAN_TX_SLOTS				(CAN_TX_QUEUE_DEPTH + 1)	/* hw buffer + queued frames */
#define CAN_SAMPLE_POINT_PERMILL	800
#define CAN_DATA_SAMPLE_POINT_PERMILL	750
#define CAN_FD_DATA_BITRATE_MAX		5000000U

typedef struct {
	twai_frame_t frame;
	uint8_t data[CAN_FD_MAX_DLEN];
} can_tx_slot_t;

static twai_node_handle_t s_node = NULL;
static QueueHandle_t s_rx_queue = NULL;		/* can_frame_t, filled from ISR (lives for the whole runtime) */
static QueueHandle_t s_tx_free_queue = NULL;	/* uint8_t slot indexes */
static can_tx_slot_t s_tx_slots[CAN_TX_SLOTS];
static DRAM_ATTR uint8_t s_rx_isr_buf[CAN_FD_MAX_DLEN];
static volatile uint32_t s_rx_dropped = 0;
static volatile uint32_t s_rx_fd_filtered = 0;

/* ------------------------------------------------------------------------- */
/* ISR callbacks                                                              */
/* ------------------------------------------------------------------------- */

static bool IRAM_ATTR on_rx_done(twai_node_handle_t handle, const twai_rx_done_event_data_t *edata, void *user_ctx)
{
	BaseType_t hp_task_woken = pdFALSE;
	twai_frame_t rx = {
		.buffer = s_rx_isr_buf,
		.buffer_len = sizeof(s_rx_isr_buf),
	};

	if(twai_node_receive_from_isr(handle, &rx) != ESP_OK)
	{
		return false;
	}

	can_frame_t out;
	memset(&out, 0, sizeof(out));

	out.identifier = rx.header.id;
	out.extd = rx.header.ide;
	out.rtr = rx.header.rtr;

	if(rx.header.fdf)
	{
#if CAN_ONCHIP_FORWARD_FD
		uint16_t len = twaifd_dlc2len(rx.header.dlc);
		out.fdf = 1;
		out.brs = rx.header.brs;
		out.esi = rx.header.esi;
		out.data_length_code = rx.header.dlc;
		out.data_len = len;
		memcpy(out.data64, s_rx_isr_buf, len);
#else
		s_rx_fd_filtered++;
		return false;
#endif
	}
	else
	{
		uint8_t dlc = rx.header.dlc > 8 ? 8 : rx.header.dlc;
		out.data_length_code = dlc;
		out.data_len = out.rtr ? 0 : dlc;
		if(!out.rtr)
		{
			memcpy(out.data, s_rx_isr_buf, dlc);
		}
	}

	if(xQueueSendFromISR(s_rx_queue, &out, &hp_task_woken) != pdTRUE)
	{
		s_rx_dropped++;
	}

	return hp_task_woken == pdTRUE;
}

static bool IRAM_ATTR on_tx_done(twai_node_handle_t handle, const twai_tx_done_event_data_t *edata, void *user_ctx)
{
	BaseType_t hp_task_woken = pdFALSE;
	const can_tx_slot_t *slot = (const can_tx_slot_t *)edata->done_tx_frame;	/* frame is the first member */

	if(slot >= &s_tx_slots[0] && slot < &s_tx_slots[CAN_TX_SLOTS])
	{
		uint8_t idx = (uint8_t)(slot - &s_tx_slots[0]);
		xQueueSendFromISR(s_tx_free_queue, &idx, &hp_task_woken);
	}

	return hp_task_woken == pdTRUE;
}

static void bus_recover_cb(void *arg, uint32_t unused)
{
	twai_node_handle_t node = (twai_node_handle_t)arg;

	if(node == s_node && node != NULL)
	{
		twai_node_recover(node);
	}
}

static bool IRAM_ATTR on_state_change(twai_node_handle_t handle, const twai_state_change_event_data_t *edata, void *user_ctx)
{
	BaseType_t hp_task_woken = pdFALSE;

	/* Same behaviour as an automatic bus-off recovery of a regular CAN node. */
	if(edata->new_sta == TWAI_ERROR_BUS_OFF)
	{
		xTimerPendFunctionCallFromISR(bus_recover_cb, handle, 0, &hp_task_woken);
	}

	return hp_task_woken == pdTRUE;
}

/* ------------------------------------------------------------------------- */
/* Helpers                                                                    */
/* ------------------------------------------------------------------------- */

static uint32_t fd_data_bitrate(uint32_t nominal)
{
	uint32_t data = nominal * 4U;

	if(data > CAN_FD_DATA_BITRATE_MAX)
	{
		data = CAN_FD_DATA_BITRATE_MAX;
	}
	if(data < nominal)
	{
		data = nominal;
	}
	return data;
}

static esp_err_t create_node(const can_backend_cfg_t *cfg, uint32_t bitrate, bool with_fd_timing)
{
	twai_onchip_node_config_t node_cfg = {
		.io_cfg = {
			.tx = TX_GPIO_NUM,
			.rx = RX_GPIO_NUM,
			.quanta_clk_out = -1,
			.bus_off_indicator = -1,
		},
		.bit_timing = {
			.bitrate = bitrate,
			.sp_permill = CAN_SAMPLE_POINT_PERMILL,
		},
		.fail_retry_cnt = cfg->auto_tx ? -1 : 0,
		.tx_queue_depth = CAN_TX_QUEUE_DEPTH,
		.intr_priority = 0,
		.flags = {
			/* SLCAN 'Y': loopback + self test so the node works without a second bus participant */
			.enable_loopback = cfg->loopback,
			.enable_self_test = cfg->loopback,
			.enable_listen_only = cfg->silent,
		},
	};

	if(with_fd_timing)
	{
		node_cfg.data_timing.bitrate = fd_data_bitrate(bitrate);
		node_cfg.data_timing.sp_permill = CAN_DATA_SAMPLE_POINT_PERMILL;
	}

	return twai_new_node_onchip(&node_cfg, &s_node);
}

/*
 * Translate the SLCAN style (SJA1000, "1 = don't care") acceptance code/mask into the
 * node driver mask filters ("1 = must match"). Code/mask are left aligned 32 bit values:
 * standard id in bits 31:21, extended id in bits 31:3.
 */
static esp_err_t configure_filters(const can_backend_cfg_t *cfg)
{
	twai_mask_filter_config_t std_f = {.is_ext = false, .no_fd = !CAN_ONCHIP_FORWARD_FD};
	twai_mask_filter_config_t ext_f = {.is_ext = true, .no_fd = !CAN_ONCHIP_FORWARD_FD};

	if(cfg->mask == 0xFFFFFFFFU)
	{
		/* accept all */
		std_f.id = 0;
		std_f.mask = 0;
		ext_f.id = 0;
		ext_f.mask = 0;
	}
	else
	{
		std_f.id = (cfg->filter >> 21) & CAN_STD_ID_MASK;
		std_f.mask = (~(cfg->mask >> 21)) & CAN_STD_ID_MASK;
		ext_f.id = (cfg->filter >> 3) & CAN_EXTD_ID_MASK;
		ext_f.mask = (~(cfg->mask >> 3)) & CAN_EXTD_ID_MASK;
	}

	esp_err_t ret = twai_node_config_mask_filter(s_node, 0, &std_f);
	if(ret != ESP_OK)
	{
		return ret;
	}
	return twai_node_config_mask_filter(s_node, 1, &ext_f);
}

/* ------------------------------------------------------------------------- */
/* Backend API                                                                */
/* ------------------------------------------------------------------------- */

esp_err_t can_backend_start(const can_backend_cfg_t *cfg)
{
	esp_err_t ret;

	if(s_node != NULL)
	{
		return ESP_ERR_INVALID_STATE;
	}

	if(s_rx_queue == NULL)
	{
		s_rx_queue = xQueueCreate(CAN_RX_QUEUE_LEN, sizeof(can_frame_t));
		s_tx_free_queue = xQueueCreate(CAN_TX_SLOTS, sizeof(uint8_t));
		if(s_rx_queue == NULL || s_tx_free_queue == NULL)
		{
			return ESP_ERR_NO_MEM;
		}
	}

	xQueueReset(s_rx_queue);
	xQueueReset(s_tx_free_queue);
	for(uint8_t i = 0; i < CAN_TX_SLOTS; i++)
	{
		xQueueSend(s_tx_free_queue, &i, 0);
	}

	/* preferred: classic + FD data timing; fall back to classic only, then to 500k */
	ret = create_node(cfg, cfg->bitrate_bps, true);
	if(ret != ESP_OK)
	{
		ESP_LOGW(TAG, "FD timing for %lu bit/s not possible (%s), classic only", (unsigned long)cfg->bitrate_bps, esp_err_to_name(ret));
		ret = create_node(cfg, cfg->bitrate_bps, false);
	}
	if(ret != ESP_OK)
	{
		ESP_LOGE(TAG, "bitrate %lu bit/s not possible (%s), falling back to 500000", (unsigned long)cfg->bitrate_bps, esp_err_to_name(ret));
		ret = create_node(cfg, 500000, false);
	}
	if(ret != ESP_OK)
	{
		s_node = NULL;
		return ret;
	}

	const twai_event_callbacks_t cbs = {
		.on_rx_done = on_rx_done,
		.on_tx_done = on_tx_done,
		.on_state_change = on_state_change,
	};

	ret = twai_node_register_event_callbacks(s_node, &cbs, NULL);
	if(ret == ESP_OK)
	{
		ret = configure_filters(cfg);
	}
	if(ret == ESP_OK)
	{
		ret = twai_node_enable(s_node);
	}
	if(ret != ESP_OK)
	{
		ESP_LOGE(TAG, "start failed: %s", esp_err_to_name(ret));
		twai_node_delete(s_node);
		s_node = NULL;
		return ret;
	}

	ESP_LOGI(TAG, "TWAI node enabled: tx=%d rx=%d %lu bit/s%s%s", TX_GPIO_NUM, RX_GPIO_NUM, (unsigned long)cfg->bitrate_bps,
			cfg->silent ? " listen-only" : "", cfg->loopback ? " loopback" : "");
	return ESP_OK;
}

void can_backend_stop(void)
{
	if(s_node == NULL)
	{
		return;
	}

	twai_node_handle_t node = s_node;

	twai_node_disable(node);
	s_node = NULL;
	twai_node_delete(node);
	/* tx slots still owned by the (deleted) hardware queue are re-initialised on the next start */
}

esp_err_t can_backend_receive(can_frame_t *frame, TickType_t ticks_to_wait)
{
	if(s_rx_queue == NULL)
	{
		return ESP_ERR_INVALID_STATE;
	}

	if(xQueueReceive(s_rx_queue, frame, ticks_to_wait) == pdTRUE)
	{
		return ESP_OK;
	}
	return ESP_ERR_TIMEOUT;
}

esp_err_t can_backend_transmit(const can_frame_t *frame, TickType_t ticks_to_wait)
{
	twai_node_handle_t node = s_node;
	uint8_t idx;

	if(node == NULL || s_tx_free_queue == NULL)
	{
		return ESP_ERR_INVALID_STATE;
	}

	if(xQueueReceive(s_tx_free_queue, &idx, ticks_to_wait) != pdTRUE)
	{
		return ESP_ERR_TIMEOUT;
	}

	can_tx_slot_t *slot = &s_tx_slots[idx];
	memset(&slot->frame, 0, sizeof(slot->frame));

	slot->frame.header.ide = frame->extd;
	slot->frame.header.rtr = frame->rtr;
	slot->frame.header.id = frame->identifier & (frame->extd ? CAN_EXTD_ID_MASK : CAN_STD_ID_MASK);
	slot->frame.buffer = slot->data;

	if(frame->fdf)
	{
		uint16_t len = frame->data_len ? frame->data_len : twaifd_dlc2len(frame->data_length_code > 15 ? 15 : frame->data_length_code);
		if(len > CAN_FD_MAX_DLEN)
		{
			len = CAN_FD_MAX_DLEN;
		}
		uint16_t dlc = twaifd_len2dlc(len);
		len = twaifd_dlc2len(dlc);	/* round up to a valid FD length */
		memset(slot->data, 0, len);
		memcpy(slot->data, frame->data64, frame->data_len ? frame->data_len : (len > 8 ? 8 : len));
		slot->frame.header.fdf = 1;
		slot->frame.header.brs = frame->brs;
		slot->frame.header.dlc = dlc;
		slot->frame.buffer_len = len;
	}
	else
	{
		uint8_t dlc = frame->data_length_code > 8 ? 8 : frame->data_length_code;
		slot->frame.header.dlc = dlc;
		if(frame->rtr)
		{
			slot->frame.buffer_len = 0;
		}
		else
		{
			memcpy(slot->data, frame->data, dlc);
			slot->frame.buffer_len = dlc;
		}
	}

	esp_err_t ret = twai_node_transmit(node, &slot->frame, 0);
	if(ret != ESP_OK)
	{
		xQueueSend(s_tx_free_queue, &idx, 0);
	}
	return ret;
}

void can_backend_flush_rx(void)
{
	if(s_rx_queue != NULL)
	{
		xQueueReset(s_rx_queue);
	}
}

uint32_t can_backend_msgs_to_rx(void)
{
	if(s_rx_queue == NULL)
	{
		return 0;
	}
	return uxQueueMessagesWaiting(s_rx_queue);
}

uint8_t can_backend_get_error_state(void)
{
	twai_node_handle_t node = s_node;
	twai_node_status_t status;

	if(node == NULL || twai_node_get_info(node, &status, NULL) != ESP_OK)
	{
		return CAN_ERR_STATE_UNKNOWN;
	}

	switch(status.state)
	{
		case TWAI_ERROR_ACTIVE:		return CAN_ERR_STATE_ACTIVE;
		case TWAI_ERROR_WARNING:	return CAN_ERR_STATE_WARNING;
		case TWAI_ERROR_PASSIVE:	return CAN_ERR_STATE_PASSIVE;
		case TWAI_ERROR_BUS_OFF:	return CAN_ERR_STATE_BUS_OFF;
		default:					return CAN_ERR_STATE_UNKNOWN;
	}
}

#endif /* CAN_BACKEND_ONCHIP */
