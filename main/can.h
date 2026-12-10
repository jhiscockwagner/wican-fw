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


#ifndef __CAN_H__
#define __CAN_H__
#include <stdint.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_err.h"
#include "soc/soc_caps.h"

/*
 * CAN backend selection.
 *  - ESP32-C3/S3 (legacy TWAI, classic CAN only): driver/twai.h, twai_message_t.
 *  - Chips with the CAN-FD capable TWAI-FD controller (ESP32-C5, ...): the legacy
 *    driver is not built, the esp_twai_onchip node driver is used instead.
 */
#if defined(SOC_TWAI_SUPPORT_FD) || defined(SOC_TWAI_FD_SUPPORTED)
#define CAN_BACKEND_ONCHIP	1
#else
#define CAN_BACKEND_ONCHIP	0
#endif

#define CAN_STD_ID_MASK		0x7FFU
#define CAN_EXTD_ID_MASK	0x1FFFFFFFU
#define CAN_FD_MAX_DLEN		64

#if CAN_BACKEND_ONCHIP
/*
 * Project owned frame type. The first fields are identical to the legacy
 * twai_message_t so that all protocol handlers (SLCAN, GVRET, RealDash, ELM327,
 * MQTT, AutoPID) compile unchanged. FD fields are added at the end; `data`
 * overlays the first 8 bytes of `data64`.
 */
typedef struct {
	union {
		struct {
			uint32_t extd: 1;			/**< Extended (29 bit) identifier */
			uint32_t rtr: 1;			/**< Remote transmission request */
			uint32_t ss: 1;				/**< Single shot (no retransmission) */
			uint32_t self: 1;			/**< Self reception request */
			uint32_t dlc_non_comp: 1;	/**< DLC is greater than 8 (classic frames) */
			uint32_t fdf: 1;			/**< CAN-FD frame */
			uint32_t brs: 1;			/**< CAN-FD bit rate switch */
			uint32_t esi: 1;			/**< CAN-FD error state indicator (rx only) */
			uint32_t reserved: 24;
		};
		uint32_t flags;
	};
	uint32_t identifier;
	uint8_t data_length_code;			/**< DLC (0..15) */
	union {
		uint8_t data[8];
		uint8_t data64[CAN_FD_MAX_DLEN];
	};
	uint8_t data_len;					/**< Payload length in bytes (0..64), FD aware */
} can_frame_t;
#else
#include "driver/twai.h"
typedef twai_message_t can_frame_t;
#endif


#define CAN_5K				0
#define CAN_10K				1
#define CAN_20K				2
#define CAN_25K				3
#define CAN_50K				4
#define CAN_100K			5
#define CAN_125K			6
#define CAN_250K			7
#define CAN_500K			8
#define CAN_800K			9
#define CAN_1000K			10
#define CAN_AUTO			11
typedef struct {
	uint8_t bus_state;
	uint8_t silent;
	uint8_t loopback;
	uint8_t auto_tx;
	uint16_t brp;
	uint8_t phase_seg1;
	uint8_t phase_seg2;
	uint8_t sjw;
	uint32_t filter;
	uint32_t mask;
	uint8_t auto_bitrate;
}can_cfg_t;


void can_enable(void);
void can_disable(void);
void can_set_silent(uint8_t flag);
void can_set_loopback(uint8_t flag);
void can_set_auto_retransmit(uint8_t flag);
void can_set_filter(uint32_t f);
void can_set_mask(uint32_t m);
void can_set_bitrate(uint8_t rate);
esp_err_t can_receive(can_frame_t *message, TickType_t ticks_to_wait);
esp_err_t can_send(can_frame_t *message, TickType_t ticks_to_wait);
void can_init(uint8_t bitrate);
uint8_t can_is_silent(void);
bool can_is_enabled(void);
uint8_t can_get_bitrate(void);
uint32_t can_msgs_to_rx(void);
void can_flush_rx(void);
uint32_t can_get_bitrate_bps(void);

/* Status for the OLED display. */
/* Milliseconds since the last received frame, or -1 if no frame was received since boot / since the bus was enabled. */
int64_t can_get_ms_since_last_frame(void);
/* Controller error state (CAN_ERR_STATE_* in can_backend.h), CAN_ERR_STATE_UNKNOWN while the bus is disabled. */
uint8_t can_get_error_state(void);
#endif
