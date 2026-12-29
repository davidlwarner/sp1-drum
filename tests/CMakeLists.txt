cmake_minimum_required(VERSION 3.20)
project(sp1_drum_host_tests LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

enable_testing()

# Shared strict warning flags for all pure C11 modules, C++17 header checks, and host unit tests
add_library(sp1_strict_warnings INTERFACE)
target_compile_options(sp1_strict_warnings INTERFACE
    -Wall
    -Wextra
    -Werror
    $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions -fno-rtti>
)

# Project include paths (portable pure C11 core, DSP, and HAL headers live under src/)
set(SP1_REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")

# Host HAL static library (pure C11 common logic + host WAV/MIDI backend)
add_library(sp1_hal_host STATIC
    "${SP1_REPO_ROOT}/src/hal/sp1_hal_common.c"
    "${SP1_REPO_ROOT}/src/hal/sp1_hal_host.c"
)
target_include_directories(sp1_hal_host PUBLIC
    "${SP1_REPO_ROOT}/src"
)
target_link_libraries(sp1_hal_host PRIVATE sp1_strict_warnings)

# Pure C11 Sequencer, 24 PPQN Clock, Euclidean, 303 Acid Bass & UI/LED Core static library
add_library(sp1_core STATIC
    "${SP1_REPO_ROOT}/src/core/euclid.c"
    "${SP1_REPO_ROOT}/src/core/clock_sync.c"
    "${SP1_REPO_ROOT}/src/core/bass303_seq.c"
    "${SP1_REPO_ROOT}/src/core/sequencer.c"
    "${SP1_REPO_ROOT}/src/core/ui_mapper.c"
    "${SP1_REPO_ROOT}/src/core/dub_seq.c"
    "${SP1_REPO_ROOT}/src/core/dub_ui_mapper.c"
    "${SP1_REPO_ROOT}/src/core/hiphop_seq.c"
    "${SP1_REPO_ROOT}/src/core/hiphop_ui_mapper.c"
)
target_include_directories(sp1_core PUBLIC
    "${SP1_REPO_ROOT}/src"
)
target_link_libraries(sp1_core PUBLIC sp1_hal_host PRIVATE sp1_strict_warnings)

# Pure C11 DSP Synth & Master FX static library (all variants)
add_library(sp1_dsp STATIC
    "${SP1_REPO_ROOT}/src/dsp/drum_voices.c"
    "${SP1_REPO_ROOT}/src/dsp/master_fx.c"
    "${SP1_REPO_ROOT}/src/dsp/dub_delay.c"
    "${SP1_REPO_ROOT}/src/dsp/dub_voices.c"
    "${SP1_REPO_ROOT}/src/dsp/hiphop_fx.c"
    "${SP1_REPO_ROOT}/src/dsp/hiphop_voices.c"
)
target_include_directories(sp1_dsp PUBLIC
    "${SP1_REPO_ROOT}/src"
)
target_link_libraries(sp1_dsp PUBLIC sp1_core PRIVATE sp1_strict_warnings)

# Offline WAV + MIDI host simulator CLIs (drum, dub, and hiphop variants)
add_executable(sp1_sim
    "${SP1_REPO_ROOT}/sim/sp1_sim.c"
)
target_link_libraries(sp1_sim PRIVATE sp1_core sp1_dsp sp1_strict_warnings m)

add_executable(sp1_dub_sim
    "${SP1_REPO_ROOT}/sim/sp1_dub_sim.c"
)
target_link_libraries(sp1_dub_sim PRIVATE sp1_core sp1_dsp sp1_strict_warnings m)

add_executable(sp1_hiphop_sim
    "${SP1_REPO_ROOT}/sim/sp1_hiphop_sim.c"
)
target_link_libraries(sp1_hiphop_sim PRIVATE sp1_core sp1_dsp sp1_strict_warnings m)

function(sp1_add_host_test target_name)
    add_executable(${target_name} ${ARGN})
    target_include_directories(${target_name} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${SP1_REPO_ROOT}/src"
    )
    target_link_libraries(${target_name} PRIVATE sp1_core sp1_dsp sp1_strict_warnings m)
    add_test(NAME ${target_name} COMMAND ${target_name})
endfunction()

sp1_add_host_test(test_smoke test_smoke.c)
sp1_add_host_test(test_hal_midi_queue test_hal_midi_queue.c)
sp1_add_host_test(test_hal_controls test_hal_controls.c)
sp1_add_host_test(test_hal_audio_sim test_hal_audio_sim.c)
sp1_add_host_test(test_hal_cpp_compat test_hal_cpp_compat.cpp)
sp1_add_host_test(test_euclid test_euclid.c)
sp1_add_host_test(test_clock_sync test_clock_sync.c)
sp1_add_host_test(test_sequencer test_sequencer.c)
sp1_add_host_test(test_bass303 test_bass303.c)
sp1_add_host_test(test_ui_mapper test_ui_mapper.c)
sp1_add_host_test(test_dub_seq test_dub_seq.c)
sp1_add_host_test(test_dub_ui_mapper test_dub_ui_mapper.c)
sp1_add_host_test(test_hiphop_seq test_hiphop_seq.c)
sp1_add_host_test(test_hiphop_ui_mapper test_hiphop_ui_mapper.c)
sp1_add_host_test(test_core_cpp_compat test_core_cpp_compat.cpp)
sp1_add_host_test(test_drum_voices test_drum_voices.c)
sp1_add_host_test(test_master_fx test_master_fx.c)
sp1_add_host_test(test_dub_delay test_dub_delay.c)
sp1_add_host_test(test_dub_voices test_dub_voices.c)
sp1_add_host_test(test_hiphop_fx test_hiphop_fx.c)
sp1_add_host_test(test_hiphop_voices test_hiphop_voices.c)
sp1_add_host_test(test_dsp_cpp_compat test_dsp_cpp_compat.cpp)
sp1_add_host_test(test_cycle_budget test_cycle_budget.c)
sp1_add_host_test(test_dub_cycle_budget test_dub_cycle_budget.c)
sp1_add_host_test(test_hiphop_cycle_budget test_hiphop_cycle_budget.c)
sp1_add_host_test(test_engine_drum test_engine_adapter.c "${SP1_REPO_ROOT}/src/core/engine_drum.c")
sp1_add_host_test(test_engine_dub test_engine_adapter.c "${SP1_REPO_ROOT}/src/core/engine_dub.c")
sp1_add_host_test(test_engine_hiphop test_engine_adapter.c "${SP1_REPO_ROOT}/src/core/engine_hiphop.c")

add_test(
    NAME test_sim_cli
    COMMAND $<TARGET_FILE:sp1_sim>
            --wav "${CMAKE_CURRENT_BINARY_DIR}/sim_cli_smoke.wav"
            --midi-csv "${CMAKE_CURRENT_BINARY_DIR}/sim_cli_smoke.csv"
            --duration-ms 500
            --bpm 120
            --quiet
)

add_test(
    NAME test_dub_sim_cli
    COMMAND $<TARGET_FILE:sp1_dub_sim>
            --wav "${CMAKE_CURRENT_BINARY_DIR}/dub_sim_cli_smoke.wav"
            --midi-csv "${CMAKE_CURRENT_BINARY_DIR}/dub_sim_cli_smoke.csv"
            --duration-ms 1000
            --kit 0
            --bpm 118
            --quiet
)

add_test(
    NAME test_hiphop_sim_cli
    COMMAND $<TARGET_FILE:sp1_hiphop_sim>
            --wav "${CMAKE_CURRENT_BINARY_DIR}/hiphop_sim_cli_smoke.wav"
            --midi-csv "${CMAKE_CURRENT_BINARY_DIR}/hiphop_sim_cli_smoke.csv"
            --duration-ms 1500
            --kit 1
            --bpm 86
            --demo-mfx
            --quiet
)
