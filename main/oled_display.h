/*
 * SSD1306 128x64 I2C status display.
 *
 * Shows AP / STA / CAN / MQTT status on boards that define OLED_I2C_SDA_GPIO / OLED_I2C_SCL_GPIO
 * in hw_config.h. On every other board both functions are empty stubs.
 *
 * The display runs in its own low priority task and never blocks the rest of the firmware: if no
 * display answers on the bus the task just retries the probe every few seconds. It follows the
 * firmware sleep state (DEV_SLEEP_BIT / DEV_AWAKE_BIT in dev_status.h) and powers the panel down
 * while the device sleeps.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */
#ifndef OLED_DISPLAY_H
#define OLED_DISPLAY_H

/* Create the display task (I2C bus, panel init and status loop). Call once, after dev_status_init(). */
void oled_display_init(void);

/* Power the panel down immediately. Call right before the firmware enters (light) sleep, the
 * display task keeps it off for as long as dev_status reports sleep. */
void oled_display_sleep(void);

#endif
