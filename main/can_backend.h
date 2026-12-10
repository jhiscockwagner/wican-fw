/*
 * This file is part of the WiCAN project.
 *
 * Internal interface between the shared CAN layer (can.c) and the hardware
 * specific TWAI backend (can_twai_legacy.c for ESP32-C3/S3, can_twai_onchip.c
 * for chips with the CAN-FD capable TWAI controller, e.g. ESP32-C5).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */
#ifndef __CAN_BACKEND_H__
#define __CAN_BACKEND_H__

#include "can.h"

typedef struct {
	uint8_t  bitrate_idx;	/* CAN_5K ... CAN_1000K */
	uint32_t bitrate_bps;	/* nominal bitrate in bit/s */
	uint8_t  silent;
	uint8_t  loopback;
	uint8_t  auto_tx;		/* automatic retransmission */
	uint32_t filter;		/* acceptance code (legacy SJA1000 semantics) */
	uint32_t mask;			/* acceptance mask, 1 = don't care (legacy semantics) */
} can_backend_cfg_t;

/* Install + start the controller. */
esp_err_t can_backend_start(const can_backend_cfg_t *cfg);
/* Stop + uninstall the controller. */
void can_backend_stop(void);
esp_err_t can_backend_receive(can_frame_t *frame, TickType_t ticks_to_wait);
esp_err_t can_backend_transmit(const can_frame_t *frame, TickType_t ticks_to_wait);
void can_backend_flush_rx(void);
uint32_t can_backend_msgs_to_rx(void);

/* Controller error state, used by the status display. CAN_ERR_STATE_UNKNOWN when the controller is not running. */
#define CAN_ERR_STATE_ACTIVE	0
#define CAN_ERR_STATE_WARNING	1
#define CAN_ERR_STATE_PASSIVE	2
#define CAN_ERR_STATE_BUS_OFF	3
#define CAN_ERR_STATE_UNKNOWN	0xFF
uint8_t can_backend_get_error_state(void);

#endif
