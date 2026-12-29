cmake_minimum_required(VERSION 3.20.0)

# Firmware variant selection: -DSP1_APP=drum (default) or -DSP1_APP=dub
set(SP1_APP "drum" CACHE STRING "SP-1 firmware variant (drum or dub)")
set_property(CACHE SP1_APP PROPERTY STRINGS drum dub)
if(NOT SP1_APP STREQUAL "drum" AND NOT SP1_APP STREQUAL "dub")
    message(FATAL_ERROR "Invalid SP1_APP='${SP1_APP}'. Expected 'drum' or 'dub'.")
endif()

# Layer per-variant Kconfig overlay (CONFIG_KERNEL_BIN_NAME="takt-drum"|"takt-dub")
list(APPEND EXTRA_CONF_FILE "${CMAKE_CURRENT_SOURCE_DIR}/prj_${SP1_APP}.conf")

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

# ── Variant Core & DSP sources (strict C11) ──────────────────────
set(SHARED_CORE_SOURCES
    src/core/euclid.c
    src/core/clock_sync.c
)

if(SP1_APP STREQUAL "dub")
    set(CORE_SOURCES
        ${SHARED_CORE_SOURCES}
        src/core/dub_seq.c
        src/core/dub_ui_mapper.c
        src/core/engine_dub.c
    )
    # drum_voices.c provides shared Flash LUTs (k_sine_lut_256, k_wavefold_lut_256)
    # and sp1_svf_set_params (0 B static SRAM; --gc-sections strips unused functions).
    set(DSP_SOURCES
        src/dsp/drum_voices.c
        src/dsp/dub_voices.c
        src/dsp/dub_delay.c
    )
else()
    set(CORE_SOURCES
        ${SHARED_CORE_SOURCES}
        src/core/bass303_seq.c
        src/core/sequencer.c
        src/core/ui_mapper.c
        src/core/engine_drum.c
    )
    set(DSP_SOURCES
        src/dsp/drum_voices.c
        src/dsp/master_fx.c
    )
endif()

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

if(SP1_APP STREQUAL "dub")
    target_compile_definitions(app PRIVATE TAKT_USB_PRODUCT_NAME="Takt Dub")
else()
    target_compile_definitions(app PRIVATE TAKT_USB_PRODUCT_NAME="Takt Drum")
endif()

# C++17, no exceptions/RTTI for embedded.
target_compile_features(app PRIVATE cxx_std_17)
target_compile_options(app PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions -fno-rtti>
)
