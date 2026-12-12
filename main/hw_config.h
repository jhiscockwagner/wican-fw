 /* This file is part of the WiCAN project.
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
#ifndef GW_CONFIG_h
#define GW_CONFIG_h

#include "esp_err.h"

/* Virtual LED ids used on boards that have a single addressable LED */
#define LED_VIRT_CONNECTED			0x40
#define LED_VIRT_ACTIVE				0x41
#define LED_VIRT_PWR				0x42

#if HARDWARE_VER == WICAN_PRO
#define FS_MOUNT_POINT              "/fatfs"
#define TX_GPIO_NUM             	2
#define RX_GPIO_NUM             	1
#define CAN_STDBY_GPIO_NUM			38

#define SDCARD_CLK                  21                 
#define SDCARD_CMD                  47
#define SDCARD_D0                   14
#define SDCARD_D1                   13
#define SDCARD_D2                   12
#define SDCARD_D3                   48

#define OBD_RESET_PIN           (GPIO_NUM_41)
#define OBD_LED_EN_PIN          (GPIO_NUM_42)
#define OBD_READY_PIN           (GPIO_NUM_7)    // High = Active, Low = Sleep
// #define CONNECTED_LED_GPIO_NUM		41  //NC pin
// #define ACTIVE_LED_GPIO_NUM			41  //NC pin
// #define BLE_EN_PIN_NUM				42  //NC pin
// #define PWR_LED_GPIO_NUM			41  //NC pin

#define BUTTON_GPIO_NUM			    8
#define IMU_INT_GPIO_NUM			3

#elif HARDWARE_VER == WICAN_WEACT_C5_CANFD
/*
 * WeAct Studio CAN-FD DevBoard V1 (ESP32-C5-WROOM-1)
 *  - on-chip TWAI-FD controller + SIT1051A transceiver (STB hard-wired low,
 *    always in normal mode: no standby GPIO, CAN_STDBY_GPIO_NUM is NOT defined)
 *  - single WS2812 status LED, user button on the BOOT strap pin
 *  - GPIO13/14 are the native USB-Serial/JTAG pins, GPIO23/24 CAN, do not reuse
 *  - GPIO8/9 carry the optional SSD1306 OLED status display (I2C)
 */
#define FS_MOUNT_POINT              "/littlefs"
#define TX_GPIO_NUM             	23
#define RX_GPIO_NUM             	24
#define LED_WS2812_GPIO				27
#define BUTTON_GPIO_NUM				28		// BOOT strap pin, active low
#define VIN_ADC_GPIO				1		// 5.1k/51k/5.1k divider
#define VIN_DIVIDER					12.0f
/* The ADC config of the VIN pin (GPIO1) has been seen to hang the chip (interrupt WDT in rtc_gpio_deinit)
 * in APStation mode. VIN monitoring is therefore OFF by default on this board; comment this out to re-enable. */
#define WEACT_C5_VIN_ADC_DISABLED
/* SSD1306 128x64 status display on I2C (FPC header: PIN2 = 3.3V, PIN5 = GPIO8, PIN4 = GPIO9, PIN1 = GND).
 * Neither pin is a strapping pin. Address 0x3C (0x3D on some modules: define OLED_I2C_ADDR to override). */
#define OLED_I2C_SDA_GPIO			8
#define OLED_I2C_SCL_GPIO			9
/* The three WiCAN status LEDs are virtual on this board and are rendered as
 * colours of the single WS2812 pixel (see led_ws2812.c). No BLE-enable pin. */
#define CONNECTED_LED_GPIO_NUM		LED_VIRT_CONNECTED
#define ACTIVE_LED_GPIO_NUM			LED_VIRT_ACTIVE
#define PWR_LED_GPIO_NUM			LED_VIRT_PWR

#else

#define FS_MOUNT_POINT              "/littlefs"
#define TX_GPIO_NUM             	0
#define RX_GPIO_NUM             	3
#define CONNECTED_LED_GPIO_NUM		8
#define ACTIVE_LED_GPIO_NUM			9
#define BLE_EN_PIN_NUM				5
#define PWR_LED_GPIO_NUM			7
#define CAN_STDBY_GPIO_NUM			6

#endif

esp_err_t hw_config_get_device_id(char *uid);

#endif
