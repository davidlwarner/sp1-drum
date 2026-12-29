cmake_minimum_required(VERSION 3.20.0)

# Firmware variant selection driven by flavors.json (e.g. -DSP1_APP=drum|dub|hiphop)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/flavors.json")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/flavors.json" TAKT_FLAVORS_JSON)
string(JSON TAKT_DEFAULT_APP GET "${TAKT_FLAVORS_JSON}" default)
string(JSON TAKT_FLAVOR_COUNT LENGTH "${TAKT_FLAVORS_JSON}" flavors)

set(SP1_APP "${TAKT_DEFAULT_APP}" CACHE STRING "SP-1 firmware variant (defined in flavors.json)")

set(TAKT_FLAVOR_IDS "")
set(TAKT_FLAVOR_FOUND FALSE)
set(TAKT_KCONFIG_OVERLAY "")
set(TAKT_USB_PRODUCT_NAME_STR "")
set(VARIANT_CORE_SOURCES "")
set(VARIANT_DSP_SOURCES "")

if(TAKT_FLAVOR_COUNT GREATER 0)
math(EXPR _takt_last_flavor "${TAKT_FLAVOR_COUNT} - 1")
foreach(_idx RANGE 0 ${_takt_last_flavor})
    string(JSON _fid GET "${TAKT_FLAVORS_JSON}" flavors ${_idx} id)
    list(APPEND TAKT_FLAVOR_IDS "${_fid}")
    if(_fid STREQUAL "${SP1_APP}")
        set(TAKT_FLAVOR_FOUND TRUE)
        string(JSON TAKT_KCONFIG_OVERLAY GET "${TAKT_FLAVORS_JSON}" flavors ${_idx} kconfig_overlay)
        string(JSON TAKT_USB_PRODUCT_NAME_STR GET "${TAKT_FLAVORS_JSON}" flavors ${_idx} usb_product_name)

        string(JSON _core_len LENGTH "${TAKT_FLAVORS_JSON}" flavors ${_idx} core_sources)
        if(_core_len GREATER 0)
            math(EXPR _core_last "${_core_len} - 1")
            foreach(_cidx RANGE 0 ${_core_last})
                string(JSON _csrc GET "${TAKT_FLAVORS_JSON}" flavors ${_idx} core_sources ${_cidx})
                list(APPEND VARIANT_CORE_SOURCES "${_csrc}")
            endforeach()
        endif()

        string(JSON _dsp_len LENGTH "${TAKT_FLAVORS_JSON}" flavors ${_idx} dsp_sources)
        if(_dsp_len GREATER 0)
            math(EXPR _dsp_last "${_dsp_len} - 1")
            foreach(_didx RANGE 0 ${_dsp_last})
                string(JSON _dsrc GET "${TAKT_FLAVORS_JSON}" flavors ${_idx} dsp_sources ${_didx})
                list(APPEND VARIANT_DSP_SOURCES "${_dsrc}")
            endforeach()
        endif()
    endif()
endforeach()
endif()

set_property(CACHE SP1_APP PROPERTY STRINGS ${TAKT_FLAVOR_IDS})
if(NOT TAKT_FLAVOR_FOUND)
    string(JOIN ", " _valid_ids ${TAKT_FLAVOR_IDS})
    message(FATAL_ERROR "Invalid SP1_APP='${SP1_APP}'. Expected one of: ${_valid_ids} (from flavors.json).")
endif()

# Layer per-variant Kconfig overlay (CONFIG_KERNEL_BIN_NAME="takt-<flavor>")
list(APPEND EXTRA_CONF_FILE "${CMAKE_CURRENT_SOURCE_DIR}/${TAKT_KCONFIG_OVERLAY}")

# Custom board definitions live in boards/
set(BOARD_ROOT ${CMAKE_CURRENT_SOURCE_DIR})

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(takt)

# ── BSP sources (board support — shared across all variants) ─────
set(BSP_SOURCES
    subsys/system/ResetBreadcrumbs.cpp
    subsys/system/Watchdog.cpp
    subsys/power/PowerManager.cpp
    drivers/charger/charger_bq24232.c
    drivers/audio/cs42l42_codec.c
    drivers/audio/tas2505_codec.c
)

# ── App sources (variant-agnostic via src/core/engine_api.h) ─────
set(APP_SOURCES
    app/main.cpp
    app/AppStateMachine.cpp
    app/MidiController.cpp
    app/Leds.cpp
)

# ── Variant Core & DSP sources (strict C11, from flavors.json) ───
set(SHARED_CORE_SOURCES
    src/core/euclid.c
    src/core/clock_sync.c
)

set(CORE_SOURCES
    ${SHARED_CORE_SOURCES}
    ${VARIANT_CORE_SOURCES}
)
set(DSP_SOURCES
    ${VARIANT_DSP_SOURCES}
)

set(HAL_SOURCES
    src/hal/sp1_hal_common.c
    src/hal/sp1_hal_zephyr.c
)

set_source_files_properties(${BSP_SOURCES} PROPERTIES
    COMPILE_OPTIONS "-Wno-unused-function"
)

set_source_files_properties(${CORE_SOURCES} ${DSP_SOURCES} ${HAL_SOURCES} PROPERTIES
    COMPILE_OPTIONS "-std=c11;-Wall;-Wextra;-Werror"
)

target_sources(app PRIVATE ${BSP_SOURCES} ${APP_SOURCES} ${CORE_SOURCES} ${DSP_SOURCES} ${HAL_SOURCES})
target_include_directories(app PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/app
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/subsys
    ${CMAKE_CURRENT_SOURCE_DIR}/drivers
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${ZEPHYR_BASE}/lib/midi2
)

target_compile_definitions(app PRIVATE TAKT_USB_PRODUCT_NAME="${TAKT_USB_PRODUCT_NAME_STR}")

# C++17, no exceptions/RTTI for embedded.
target_compile_features(app PRIVATE cxx_std_17)
target_compile_options(app PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions -fno-rtti>
)
