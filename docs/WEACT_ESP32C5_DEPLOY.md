# WiCAN firmware on the WeAct ESP32-C5 CAN-FD DevBoard V1

Board target: `weact_esp32c5_canfd` (ESP32-C5-WROOM-1-N16R8: 16 MB flash, 8 MB PSRAM, IDF v5.5.2).

## What works / what is different

| Item | State |
|---|---|
| CAN | On-chip TWAI-FD controller + SIT1051A, **GPIO23 (TX) / GPIO24 (RX)**, classic CAN 5 k - 1 M. The transceiver STB pin is hard-wired low (always active), so there is no standby GPIO. Frame type and driver are CAN-FD ready; SLCAN/GVRET/ELM327/... stay classic (received FD frames are filtered out in hardware) |
| Protocols | SLCAN, GVRET (SavvyCAN), RealDash, ELM327, MQTT, AutoPID - same API as on the ESP32-C3 |
| Wi-Fi | 2.4 GHz AP (`WiCAN_xxxxxx`, web UI at `http://192.168.80.1`) and station mode |
| BLE | Bluedroid GATT server, BLE 4.2 legacy advertising (no Classic Bluetooth on the C5) |
| Status LED | One WS2812 on GPIO27, see [LED colours](#led-colours) |
| Battery voltage | GPIO1 through the 12:1 divider (Vin 6 - 36 V), shown in the web UI / MQTT. **Sleep mode is disabled**: the board has no wake-up/power switching circuit |
| Not present | SD card, BLE-enable switch, battery sleep wake-up, OBD protocol chip |
| Do not reuse | GPIO13/14 (USB-Serial/JTAG), GPIO23/24 (CAN), GPIO27 (LED), GPIO28 (BOOT button) |
| PSRAM | Not used by the firmware yet |

The CAN backend for this chip lives in `main/can_twai_onchip.c`; the ESP32-C3/S3 path (`main/can_twai_legacy.c`) is the unchanged original driver.

### LED colours

| Colour | Meaning |
|---|---|
| off | booting |
| green | firmware running |
| cyan (green + blue) | a TCP/UDP, WebSocket, MQTT or BLE client is connected |
| yellow (green + red) | CAN traffic (flashes) |
| white | connected + CAN traffic |

### OLED status display (optional)

An SSD1306 128x64 I2C module can be attached to the FPC header. It is optional: without it the firmware runs as before
(the display task only probes the bus every 10 s).

| Display | Board |
|---|---|
| GND | FPC PIN1 |
| VCC (3.3 V) | FPC PIN2 |
| SCL | FPC PIN4 = GPIO9 |
| SDA | FPC PIN5 = GPIO8 |

Address 0x3C (define `OLED_I2C_ADDR` in `main/hw_config.h` for modules at 0x3D); pins are `OLED_I2C_SDA_GPIO` / `OLED_I2C_SCL_GPIO`.
SH1106 based modules are not supported.

```
WiCAN Up 1d 02:13:45      uptime
AP ON  clients 2          Wi-Fi access point state / connected clients
STA 192.168.100.100       station IP ("STA connecting..." / "STA off")
RSSI -61dBm Vin 12.6V     station signal, input voltage
CAN OK 500k               OK = frame within 5 s, IDLE = no traffic, ERR-WARN / ERR-PASSIVE / BUS-OFF, OFF
Last frame 3s             time since the last received CAN frame
MQTT OK                   OFF (disabled) / OK / DISCONNECTED
Last push 4s              time since the last successful MQTT publish
```

A splash with the firmware version is shown for 2 s at power-up. The panel is switched off while the firmware
sleeps (`DEV_SLEEP_BIT`) and re-initialised on wake-up. This board never enters sleep mode, so there the display stays on.

---

## Path A - prebuilt image + browser flasher (no toolchain)

1. Download `wican-weact-c5-merged.bin` from the Releases page (tag `weact-c5-*`), or use the hosted web flasher page (`web-flasher/`, published to GitHub Pages by the CI).
2. Open the flasher in **Chrome or Edge** on a desktop (Web Serial is required).
3. Connect the board with a USB-C **data** cable to the USB-C port of the module.
4. If no serial port appears: hold **BOOT** (GPIO28), tap **RESET**, release **BOOT** (download mode).
5. Click *Install*, select the *USB JTAG/serial debug unit* port, tick *Erase device* on the first install.
6. The merged image is written at offset **0x0**. Press RESET when it is done.

Fallback without ESP Web Tools: open <https://espressif.github.io/esptool-js/>, connect, add `wican-weact-c5-merged.bin` at address `0x0`, *Program*.

Command line alternative:

```bash
pip install esptool
esptool.py --chip esp32c5 -p /dev/ttyACM0 write_flash 0x0 wican-weact-c5-merged.bin
```

---

## Path B - build from source with VSCode + the ESP-IDF extension

Order matters: **drivers -> Git/Python -> VSCode -> extension -> IDF -> clone -> build -> flash**.

1. **USB drivers.** None needed on Windows 10/11, macOS or Linux (the board enumerates as a native USB-Serial/JTAG device). On Linux add yourself to the serial group and re-login: `sudo usermod -aG dialout $USER` (Arch: `uucp`), and install the Espressif udev rules (<https://docs.espressif.com/projects/esp-idf/en/v5.5.2/esp32c5/api-guides/tools/idf-tools.html>).
2. Install **Git** and **Python 3.9+** (Windows: the ESP-IDF extension installer can fetch both).
3. Install **Visual Studio Code**.
4. In VSCode install the Espressif extension **"ESP-IDF"** (`espressif.esp-idf-extension`), run **`ESP-IDF: Configure ESP-IDF Extension`** -> *Express* -> select **ESP-IDF v5.5.2** and let it install the tools (several GB).
5. Clone the repository and open the folder:

   ```bash
   git clone -b weact-esp32c5-canfd https://github.com/jhiscockwagner/wican-fw wican-fw
   code wican-fw
   ```

6. Set the target and board once (command palette):
   * `ESP-IDF: Set Espressif Device Target` -> **esp32c5** (chip revision: the default).
   * Select the serial port with `ESP-IDF: Select Port to Use` (the `ttyACM`/`COM` device of the board).
   * **Recommended:** build with the provided script. It keeps the generated C5 config in `sdkconfig.weact_c5` and `build_c5/`, so the committed ESP32-C3 `sdkconfig` is never overwritten. Open an *ESP-IDF terminal* (`ESP-IDF: Open ESP-IDF Terminal`) and run:

     ```bash
     tools/weact_c5/build.sh          # Windows: .\tools\weact_c5\build.ps1
     ```

     This runs `idf.py -B build_c5 -DSDKCONFIG=sdkconfig.weact_c5 -DSDKCONFIG_DEFAULTS=sdkconfig.defaults.esp32c5 -DWICAN_BOARD=weact_esp32c5_canfd set-target esp32c5 build` and also writes the single image `wican-weact-c5-merged.bin`.
   The plain VSCode *Build* button also works, because `sdkconfig.defaults` + `sdkconfig.defaults.esp32c5` are picked up automatically **when the config is generated by `Set Espressif Device Target` -> esp32c5**. Caveats: it rewrites the tracked ESP32-C3 `sdkconfig` (restore with `git checkout sdkconfig`), and a `sdkconfig` generated earlier without these defaults wins over them. If the build fails with `The sdkconfig does not contain the WeAct ESP32-C5 settings`, `app partition is too small ... Part 'factory'`, `unknown type name 'httpd_ws_frame_t'`, `no member named 'is_websocket'` or `esp_bt.h: No such file`, delete `sdkconfig`, `sdkconfig.old` and the `build` folder (`ESP-IDF: Full Clean`), then run `Set Espressif Device Target` -> esp32c5 again.
7. Flash and monitor from the same terminal:

   ```bash
   idf.py -B build_c5 -DSDKCONFIG=sdkconfig.weact_c5 -DWICAN_BOARD=weact_esp32c5_canfd -p /dev/ttyACM0 flash monitor
   ```

   (or flash `wican-weact-c5-merged.bin` at 0x0 as in Path A).

Building without VSCode: use the `espressif/idf:v5.5.2` container, e.g.

```bash
docker run --rm -v "$PWD:/project" -w /project -u "$(id -u):$(id -g)" -e HOME=/tmp espressif/idf:v5.5.2 tools/weact_c5/build.sh
```

PlatformIO is **not** supported: its ESP32-C5 / IDF 5.5 support relies on forks, and an Arduino core path cannot run this firmware.

Regression check of the stock board: `idf.py -B build_c3 build` (default `WICAN_BOARD=v300`, ESP32-C3) must still build.

### Board selection

`/CMakeLists.txt` picks the board from `-DWICAN_BOARD=<name>` (or the `WICAN_BOARD` environment variable): `weact_esp32c5_canfd`, `v300` (default), `v210`, `usb_v100`, `pro`. With the `esp32c5` target and no explicit board, the WeAct board is selected. The C5 build uses its own `sdkconfig.weact_c5` and `dependencies.lock.weact_esp32c5`, so the committed ESP32-C3 files are never rewritten.

### Flash layout (16 MB)

| Partition | Offset | Size |
|---|---|---|
| bootloader | 0x2000 | |
| partition table | 0x8000 | |
| nvs | 0x9000 | 16 KB |
| otadata | 0xD000 | 8 KB |
| phy_init | 0xF000 | 4 KB |
| ota_0 | 0x10000 | 4 MB |
| ota_1 | 0x410000 | 4 MB |
| storage (LittleFS) | 0x810000 | 7 MB |

---

## First boot checklist

1. `idf.py monitor` (or any serial terminal on the USB port): the log shows `project_hardware_rev: WeAct ESP32-C5 CAN-FD` and `TWAI node enabled: tx=23 rx=24 500000 bit/s`.
2. LED: green while running.
3. Join the Wi-Fi AP `WiCAN_xxxxxx` (2.4 GHz, default password `@meatpi#`, WPA2/WPA3 mixed mode; if a client refuses it, try another device and check that the board's saved `config.json` still has `"ap_pass":"@meatpi#"` in the boot log), open `http://192.168.80.1` for the web UI. Configure CAN bitrate, protocol (SLCAN / SavvyCAN / ELM327 ...), BLE and MQTT there. LED turns cyan when a client connects.
4. Bench test without a bus: open the SLCAN channel in loopback mode with the `Y` command (TCP `192.168.80.1:3333`, e.g. `S6\r` `Y\r` `t12320011\r` - the frame is received back), or connect the board to a second CAN node with `O`. On a real bus use 500 kbit/s first, terminate the bus (the board has split termination with solder jumper `K3`) and confirm `t...` frames in SavvyCAN (TCP `192.168.80.1:3333`) or any SLCAN client.
5. Vin: apply 6-36 V to the OBD/screw terminal; the web UI battery voltage should match a multimeter within ~0.2 V.
6. OTA: use the web UI firmware update with `build_c5/wican-fw_weact_c5_*.bin` (must stay below 4 MB).

## Known limits / next steps

* CAN-FD frames on the bus are acknowledged by the controller but not forwarded to the protocols (build with `-DCAN_ONCHIP_FORWARD_FD=1` to pass them on for debugging); an SLCAN FD extension (`d/D/b/B`, data bitrate command) is the next step.
* Bitrates come from the preset table (`S0`..`S8`, web UI), as on the ESP32-C3 (custom `s` BTR values are parsed but ignored by the stock firmware). The C5 controller derives bit timing from bitrate + 80 % sample point (40 MHz TWAI clock); a rate it cannot reach falls back to 500 kbit/s with a log message.
* Bluedroid on the ESP32-C5 uses the BLE 4.2 legacy advertising API (`CONFIG_BT_BLE_42_FEATURES_SUPPORTED`).
* Wi-Fi stays on 2.4 GHz; 5 GHz (`esp_wifi_set_band_mode`) can be added later.
