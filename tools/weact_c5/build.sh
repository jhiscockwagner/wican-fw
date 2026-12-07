#!/usr/bin/env bash
# Build the WiCAN firmware for the WeAct ESP32-C5 CAN-FD DevBoard V1 and create a single
# merged image that can be flashed at offset 0x0 (esptool / web flasher).
#
# Usage:  tools/weact_c5/build.sh [clean]
# Needs an activated ESP-IDF v5.5.x environment (. $IDF_PATH/export.sh) or the
# espressif/idf:v5.5.2 container.  Output: build_c5/ and wican-weact-c5-merged.bin
set -euo pipefail

cd "$(dirname "$0")/../.."

BUILD_DIR=build_c5
export WICAN_BOARD=weact_esp32c5_canfd
# (the C5 component lock file dependencies.lock.weact_esp32c5 is selected in /CMakeLists.txt)

IDF_ARGS=(-B "$BUILD_DIR"
          "-DSDKCONFIG=$PWD/sdkconfig.weact_c5"
          "-DSDKCONFIG_DEFAULTS=$PWD/sdkconfig.defaults.weact_esp32c5"
          "-DWICAN_BOARD=$WICAN_BOARD")

if [[ "${1:-}" == "clean" ]]; then
    rm -rf "$BUILD_DIR" sdkconfig.weact_c5
fi

if [[ ! -f "$BUILD_DIR/CMakeCache.txt" ]]; then
    idf.py "${IDF_ARGS[@]}" set-target esp32c5
fi
idf.py "${IDF_ARGS[@]}" build

(cd "$BUILD_DIR" && esptool.py --chip esp32c5 merge_bin -o ../wican-weact-c5-merged.bin @flash_args)
# publish the same image for the web flasher page
cp wican-weact-c5-merged.bin web-flasher/wican-weact-c5-merged.bin

echo
echo "Done: $PWD/wican-weact-c5-merged.bin  (flash at 0x0)"
echo "      idf.py ${IDF_ARGS[*]} -p <PORT> flash monitor"
