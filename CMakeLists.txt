# The following lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.5)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

set(WICAN_V210 1)
set(WICAN_V300 2)
set(WICAN_USB_V100 3)
set(WICAN_PRO 4)
set(WICAN_WEACT_C5_CANFD 5)

set(WICAN_V210_STR "OBD")
set(WICAN_V300_STR "OBD")
set(WICAN_USB_V100_STR "USB")
set(WICAN_PRO_STR "OBD-PRO")
set(WICAN_WEACT_C5_CANFD_STR "C5-CANFD")

# Set these without quotes, as they're string literals
set(WICAN_V210_PREF "obd")
set(WICAN_V300_PREF "obd")
set(WICAN_USB_V100_PREF "usb")
set(WICAN_PRO_PREF "obd_pro")
set(WICAN_WEACT_C5_CANFD_PREF "weact_c5")

add_definitions(-DWICAN_V210=${WICAN_V210})
add_definitions(-DWICAN_V300=${WICAN_V300})
add_definitions(-DWICAN_USB_V100=${WICAN_USB_V100})
add_definitions(-DWICAN_PRO=${WICAN_PRO})
add_definitions(-DWICAN_WEACT_C5_CANFD=${WICAN_WEACT_C5_CANFD})

add_definitions(-DWICAN_V210_STR="${WICAN_V210_STR}")
add_definitions(-DWICAN_V300_STR="${WICAN_V300_STR}")
add_definitions(-DWICAN_USB_V100_STR="${WICAN_USB_V100_STR}")
add_definitions(-DWICAN_PRO_STR="${WICAN_PRO_STR}")
add_definitions(-DWICAN_WEACT_C5_CANFD_STR="${WICAN_WEACT_C5_CANFD_STR}")

execute_process(
    COMMAND git describe --tags --always --dirty
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    OUTPUT_VARIABLE GIT_SHA
    OUTPUT_STRIP_TRAILING_WHITESPACE
)

set(GIT_SHA1 "${GIT_SHA}")
string(REPLACE "." "" GIT_SHA "${GIT_SHA}")

add_definitions(-DGIT_SHA="${GIT_SHA1}")

# Board selection.
# Either pass -DWICAN_BOARD=<board> on the cmake / idf.py command line
#   (weact_esp32c5_canfd | v300 | v210 | usb_v100 | pro),
# or edit the default below. When building for the esp32c5 target without an
# explicit WICAN_BOARD, the WeAct ESP32-C5 CAN-FD board is selected.
if(NOT DEFINED WICAN_BOARD AND DEFINED ENV{WICAN_BOARD})
    set(WICAN_BOARD $ENV{WICAN_BOARD})
endif()

if(NOT DEFINED WICAN_BOARD)
    if("${IDF_TARGET}" STREQUAL "esp32c5" OR "$ENV{IDF_TARGET}" STREQUAL "esp32c5")
        set(WICAN_BOARD "weact_esp32c5_canfd")
    else()
        set(WICAN_BOARD "v300")
    endif()
endif()

# Uncomment and use one of the following as needed (legacy method, overridden by WICAN_BOARD)
if("${WICAN_BOARD}" STREQUAL "weact_esp32c5_canfd")
    set(HARDWARE_VER ${WICAN_WEACT_C5_CANFD})
elseif("${WICAN_BOARD}" STREQUAL "v210")
    set(HARDWARE_VER ${WICAN_V210})
elseif("${WICAN_BOARD}" STREQUAL "usb_v100")
    set(HARDWARE_VER ${WICAN_USB_V100})
elseif("${WICAN_BOARD}" STREQUAL "pro")
    set(HARDWARE_VER ${WICAN_PRO})
elseif("${WICAN_BOARD}" STREQUAL "v300")
    set(HARDWARE_VER ${WICAN_V300})
else()
    message(FATAL_ERROR "Unknown WICAN_BOARD '${WICAN_BOARD}'")
endif()
message(STATUS "WiCAN board: ${WICAN_BOARD} (HARDWARE_VER=${HARDWARE_VER})")

add_definitions(-DHARDWARE_VER=${HARDWARE_VER})

# The ESP32-C5 board has its own component lock file, the committed dependencies.lock stays ESP32-C3
if(HARDWARE_VER EQUAL ${WICAN_WEACT_C5_CANFD})
    idf_build_set_property(DEPENDENCIES_LOCK dependencies.lock.weact_esp32c5)
endif()

set(PROJECT_PREF "wican-fw")

# Set HW_PREF based on HARDWARE_VER
if (HARDWARE_VER EQUAL ${WICAN_WEACT_C5_CANFD})
    set(HW_PREF "${WICAN_WEACT_C5_CANFD_PREF}")
    set(HW_VER "${WICAN_WEACT_C5_CANFD_STR}")
elseif (HARDWARE_VER EQUAL ${WICAN_PRO})
    set(HW_PREF "${WICAN_PRO_PREF}")
    set(HW_VER "${WICAN_PRO_STR}")
elseif (HARDWARE_VER EQUAL ${WICAN_USB_V100})
    set(HW_PREF "${WICAN_USB_V100_PREF}")
    set(HW_VER "${WICAN_USB_V100_STR}")
elseif (HARDWARE_VER EQUAL ${WICAN_V210})
    set(HW_PREF "${WICAN_V210_PREF}")
    set(HW_VER "${WICAN_V210_STR}")
else()
    set(HW_PREF "${WICAN_V300_PREF}")
    set(HW_VER "${WICAN_V300_STR}")
endif()

add_definitions(-DHARDWARE_VERSION="${HW_VER}")

# Form the project binary name
set(PRJ_BIN "${PROJECT_PREF}_${HW_PREF}_${GIT_SHA}")
project("${PRJ_BIN}")
