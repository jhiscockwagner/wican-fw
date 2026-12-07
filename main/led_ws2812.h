/*
 * This file is part of the WiCAN project.
 *
 * Status LED abstraction.
 *
 * Boards with the three discrete WiCAN LEDs (connected / active / power) drive plain GPIOs.
 * Boards with a single addressable WS2812 pixel (LED_WS2812_GPIO defined in hw_config.h, e.g.
 * the WeAct ESP32-C5 CAN-FD board) render the same three logical LEDs as colours of that pixel:
 *
 *    power      -> green   (level 1 = on)
 *    connected  -> blue    (level 0 = on, active low like the discrete LEDs)
 *    active     -> red     (level 0 = on, flashes with CAN traffic)
 *
 * The combinations give: green = idle/running, cyan = client connected, yellow = CAN activity,
 * white = connected + CAN activity.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */
#ifndef LED_WS2812_H
#define LED_WS2812_H

#include <stdint.h>
#include "hw_config.h"

#ifdef LED_WS2812_GPIO

/* Initialise the WS2812 pixel (all logical LEDs off). */
void led_ws2812_init(void);
/* Drop-in replacement for gpio_set_level() on the logical LED ids from hw_config.h. */
void board_led_set(int led, uint32_t level);

#else

#include "driver/gpio.h"

static inline void led_ws2812_init(void) {}
static inline void board_led_set(int led, uint32_t level)
{
	gpio_set_level((gpio_num_t)led, level);
}

#endif

#endif
