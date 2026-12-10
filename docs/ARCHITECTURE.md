# SP-1 Euclidean Drum Machine — Firmware Architecture & Roadmap

## 1. System Overview

This firmware transforms the Teenage Engineering Stem Player SP-1 (Nordic nRF52840, 64 MHz Cortex-M4F with FPU, 256 KB SRAM, 1 MB Flash) into a standalone 4-track Euclidean drum machine featuring:

- **Pure C11 Sequencer & Clock Core (`src/core/`):** 4-track Bjorklund Euclidean rhythm generator, Track 4 303-style scale-quantized acid bass sequencer (`bass303_seq.c`), 5-mode UI & PWM LED renderer, and jitter-tolerant 24 PPQN USB-C MIDI clock master/follower sync (Ch 1 drums + Ch 2 melodic 303).
- **Pure C11 Drum + 303 Bass DSP & Performance FX Engine (`src/dsp/`):** 4 synthesized voices (Kick, Snare/Rim, Hi-Hat, 303 Acid Bass with PolyBLEP Saw/Sq + 18 dB/oct Diode TPT filter + Kick side-chain ducking) + stereo master FX bus running at 48 kHz.
- **Thin SP-1 Zephyr HAL (`src/hal/`):** Bridges the portable C11 engine to the SP-1's nRF52840 peripherals (I2S0 48 kHz EasyDMA, CS42L42 headphone codec, TAS2505 speaker amp, SAADC analog faders and button ladders, PWM2/PWM3 LEDs, USB-C MIDI 2.0/1.0 UMP).
- **Host Simulator & Unit Tests (`tests/`):** Compiles `src/core/` and `src/dsp/` natively under x86_64 `gcc` and `clang` (`-std=c11 -Wall -Wextra -Werror`) with zero Zephyr dependencies, enabling offline WAV rendering and deterministic MIDI/clock regression testing without hardware attached.

---

## 2. Layered Architecture & Upstream Isolation

All new drum machine code is strictly isolated under `src/` (`src/core/`, `src/dsp/`, `src/hal/`). Upstream `ericlewis/sp1-midi` directories (`boards/`, `drivers/`, `subsys/`, `app/`) remain untouched except for minimal entry-point wiring introduced in Milestone 1+, preserving clean upstream cherry-picks and future rebasing onto `Worldwave/Wakes`.

```mermaid
flowchart TD
    subgraph Core["Pure C11 Portable Engine (Zero Zephyr Dependencies)"]
        SEQ["src/core/: Bjorklund Sequencer, 24 PPQN Clock & LED Renderer"]
        DSP["src/dsp/: 4-Voice Drum Synth + Master FX Bus (48 kHz)"]
        SEQ -->|"Lock-free trigger & accent events"| DSP
    end

    subgraph HAL["Thin SP-1 Hardware Abstraction Layer (src/hal/)"]
        AUDIO["hal_audio: I2S0 EasyDMA Pump + CS42L42 / TAS2505 Init"]
        INPUT["hal_controls: SAADC Faders (AIN2/3/6/7) + Button Ladders (AIN0/1) + Fn GPIO"]
        LEDS["hal_leds: PWM2 Track LEDs + PWM3 Play LEDs"]
        MIDI["hal_midi: USB-C MIDI UMP 24 PPQN Clock & CC Bridge"]
    end

    subgraph Host["Host Offline Test & Simulator Harness (tests/)"]
        CTEST["CTest Unit Suite (gcc & clang -Wall -Wextra -Werror)"]
        SIM["Offline WAV & MIDI Simulator (Milestone 1)"]
    end

    subgraph BSP["Upstream SP-1 Zephyr BSP (ericlewis/sp1-midi)"]
        ZEPHYR["boards/ + drivers/ + subsys/ (Watchdog, PowerManager) + Zephyr v4.3.1"]
    end

    DSP -->|"Stereo PCM DMA blocks"| AUDIO
    SEQ -->|"8x Q8 LED brightness targets"| LEDS
    INPUT -->|"Atomic parameter snapshots"| SEQ
    INPUT -->|"Atomic parameter snapshots"| DSP
    MIDI <-->|"24 PPQN Clock / Start / Stop / CC"| SEQ
    HAL --> ZEPHYR
    Core --> CTEST
    Core --> SIM
```

### Module Boundaries

| Layer | Directory | Language / Standard | Allowed Includes | Tested On |
|---|---|---|---|---|
| **Core Sequencer & Clock** | `src/core/` | C11 (`-Wall -Wextra -Werror`) | C11 std headers (`stdint.h`, `stdbool.h`, `stddef.h`, `string.h`, `math.h`) only | Host (`gcc`, `clang`) + ARM (`arm-zephyr-eabi-gcc`) |
| **Audio DSP & FX** | `src/dsp/` | C11 (`-Wall -Wextra -Werror`) | C11 std headers + `src/core/` event types only | Host (`gcc`, `clang`) + ARM (`arm-zephyr-eabi-gcc`) |
| **SP-1 HAL** | `src/hal/` | C11 / C++17 (no RTTI/exceptions) | Zephyr APIs, `drivers/audio/`, `subsys/`, `src/core/`, `src/dsp/` | ARM (`stem_player` Zephyr target) |
| **Upstream BSP** | `boards/`, `drivers/`, `subsys/`, `app/` | Upstream C / C++17 | Untouched upstream `ericlewis/sp1-midi` | ARM (`stem_player` Zephyr target) |

---

## 3. Verified Hardware Interface Summary (nRF52840 SP-1)

Grounded directly in `boards/teenageengineering/stem_player/stem_player.dts` and `stem_player-pinctrl.dtsi`:

- **4x Analog Faders (12-bit SAADC):** `Fader 1 = AIN3 (P0.05)`, `Fader 2 = AIN6 (P0.30)`, `Fader 3 = AIN2 (P0.04)`, `Fader 4 = AIN7 (P0.31)`.
- **Buttons:** Track 1–4 + Play resistor ladder on `AIN0 (P0.02)`; RWD / Vol- / FWD / Vol+ resistor ladder on `AIN1 (P0.03)`; Function (`••`) button on GPIO `P0.27` (active-low, 3 s hold triggers `sys_poweroff()`); common rail `P1.10`.
- **8x PWM LEDs (1024 µs period):** `PWM2` Track LEDs (`P0.29`, `P0.26`, `P1.15`, `P1.14`); `PWM3` Play LEDs (`P0.01`, `P1.12`, `P0.00`, `P1.13`).
- **Audio Path:** External 3.072 MHz oscillator (`P0.13` hog) → `I2C0` (`P1.07` SDA / `P1.11` SCL) CS42L42 headphone codec (`0x48`, reset `P0.15`) + TAS2505 speaker amp (`0x18`, reset `P0.09`) → `I2S0` master (`BCLK P0.12`, `LRCK P0.11`, `SDOUT P1.09`) @ 48 kHz.
- **USB-C Composite Stack:** `zephyr_udc0` Full-Speed USB (`usbd_midi2` UMP MIDI + `cdc_acm_uart0` debug shell).
- **Bootloader & Recovery:** `T1+T4` held on USB-C plug-in enters the protected Teenage Engineering bootloader (`0x00000`–`0x1FFFF`) for Web Serial `.bin` flashing via `solderless.engineering`. App images MUST remain linked at `0x20000` (`CONFIG_USE_DT_CODE_PARTITION=y`).

---

## 4. Real-Time Concurrency & Hard-RT Contract

```mermaid
flowchart LR
    USB["USB-C MIDI RX (USBD callback / fast path)"] -->|"Lock-free SPSC ring (clock ticks & CCs)"| CORE
    CTL["Control Thread (~50 Hz SAADC + Buttons + Power/WDT)"] -->|"Atomic param snapshot (double-buffered struct)"| CORE
    subgraph RT["High-Priority Audio Render Thread (48 kHz, 96-frame / 2 ms DMA blocks)"]
        CORE["src/core/ sample-accurate 24 PPQN tick"] --> SYNTH["src/dsp/ 4-voice render + Master FX"]
    end
    SYNTH -->|"K_MEM_SLAB static DMA block -> i2s_write()"| I2S["nRF52840 I2S0 EasyDMA"]
    CORE -->|"Atomic 8x LED brightness array"| LEDT["LED / UI Cadence (50 Hz PWM2/PWM3)"]
```

- **Zero heap allocation after boot:** No `malloc`/`free`/`k_malloc`/`new` anywhere in `src/core/`, `src/dsp/`, or post-init `src/hal/`.
- **Zero blocking calls in RT paths:** No mutexes, `k_sleep`, `printk`/`LOG_*`, eMMC I/O, or runtime divisions inside the audio render loop or 24 PPQN timer callbacks.
- **CPU Cycle Budget (nRF52840 @ 64 MHz):** `1,333` cycles/sample ceiling at 48 kHz (`128,000` cycles per 96-frame / 2 ms block). Target DSP utilization `<= 55%` (`~690` cycles/sample) using `uint32_t` phase accumulators, Flash-resident `const float` LUTs, single-precision FPU (`f` literals), and Cytomic TPT SVFs.

---

## 5. Memory & Real-Time Cycle Budget (Baseline vs. Measured Production Firmware)

Measured on stock `ericlewis/sp1-midi` vs. complete `sp1-drum` Milestone 4 production firmware built with Zephyr `v4.3.1` + Zephyr SDK `0.17.4` (`-DBOARD=stem_player -DSNIPPET=cdc-acm-console`):

| Component | FLASH (`slot0_partition`: 892 KB) | SRAM (`sram0`: 256 KB) | Notes |
|---|---:|---:|---|
| **Measured Baseline (`sp1-midi`)** | **190,060 B (20.81%)** | **48,732 B (18.59%)** | `text=186,348`, `data=3,704`, `bss=45,030` |
| `src/core/` (32nd-Slot Sequencer, 24 PPQN Clock, 4-Mode UI/LEDs) | ~12 KB | 1,156 B | `sp1_sequencer_t` (`848 B`) + `sp1_ui_mapper_t` (`308 B`) |
| `src/dsp/` (4 Voices, 4 Kits, Channel Strips, Dub Siren, LUTs) | ~15 KB | 504 B | `2,312 B` LUTs & kits in `.rodata` Flash; `sp1_drum_synth_t` (`504 B`) in BSS |
| `src/dsp/` Master Stutter + Tape Dub Delay Buffers | ~5 KB | 49,344 B | `32 KB` circular stereo stutter (`8,192` frames) + `16 KB` `8 kHz` tape pitch-glide dub delay + SVF state |
| `src/hal/` (I2S0 `K_MEM_SLAB`, Audio Stack, SPSC Queues, DWT Profiler) | ~4 KB | ~13.7 KB | `8 x 768 B` I2S DMA slab (`6,144 B`) + `4,096 B` audio thread stack + `1,536 B` float scratch + `1,048 B` MIDI SPSC queues |
| **Total Production Firmware (`sp1-drum`)** | **~182 KB (~20.4%)** | **~114 KB (~44.5%)** | **Safely below the `128 KB` (`131,072 B`) CI static SRAM gate (`> 140 KB` SRAM free)** |

- **Cortex-M4F Audio Block Cycle Profiling (`DWT->CYCCNT` @ 64 MHz):**
  - **Hard 100% Real-Time Ceiling:** `128,000` cycles per 96-frame (`2.0 ms` @ 48 kHz) stereo block (`1,333.3` cycles/frame).
  - **Target `<= 55%` Budget:** `70,400` cycles/block (`733.3` cycles/frame).
  - **Measured Worst-Case 4-Voice Polyphony + Active Channel Tone Filters + Dub Siren + All Master FX + Staggered 50 Hz UI/LED Ticks:** **`64,850` avg / `65,784` peak cycles/block (`50.7%` avg / `51.4%` peak CPU)**, zero `__aeabi_d*` soft-float double promotions, and zero I2S DMA underruns.

---

## 6. Milestone 1–4 Roadmap Checklist

### Milestone 0 — Workspace Harness, Rules, Skills, Knowledge Graph & Reference Resources *(Complete)*
- [x] Configure `origin` (`davidlwarner/sp1-drum`) and `upstream` (`ericlewis/sp1-midi`) git remotes.
- [x] Clone `SP-1-dev`, `sp1-tape-looper`, and `Wakes` into gitignored `reference/`.
- [x] Install user-space Zephyr `v4.3.1` + SDK `0.17.4` and verify clean stock `sp1-midi` baseline build + FLASH/RAM footprint.
- [x] Build deterministic AST knowledge graph across repo + `reference/` (`graphify-out/`).
- [x] Establish `.gemini/rules/embedded-audio.md`, `.gemini/rules/graphify.md`, `.gemini/skills/sp1-hardware-map/SKILL.md`, and `.gemini/skills/embedded-dsp-c/SKILL.md`.
- [x] Scaffold zero-dependency host C11 test harness (`tests/` + `ctest`) verified on `gcc` and `clang` with `-Wall -Wextra -Werror`.

### Milestone 1 — HAL Decoupling (`src/hal/`) & Host WAV/MIDI Offline Simulator *(Complete)*
- [x] Define clean C11 HAL interface headers (`src/hal/sp1_hal.h`, `hal_audio.h`, `hal_controls.h`, `hal_midi.h`) decoupling platform peripherals from `src/core/` and `src/dsp/`.
- [x] Implement SP-1 Zephyr HAL adapters (`src/hal/sp1_hal_common.c`, `src/hal/sp1_hal_zephyr.c`) wrapping upstream `drivers/audio/` (CS42L42/TAS2505), SAADC faders/buttons, PWM2/PWM3 LEDs, and USB-C MIDI UMP without mutating upstream BSP internals.
- [x] Build a host offline WAV + MIDI event simulator (`sim/sp1_sim.c`, `src/hal/sp1_hal_host.c`) exporting 48 kHz 16-bit stereo `.wav` files + MIDI CSV logs for rapid desktop iteration.
- [x] Add automated host CTest coverage for HAL ring-buffer/snapshot contracts and simulator smoke output.

### Milestone 2 — Pure C11 Euclidean Sequencer, PWM LED Renderer & 24 PPQN MIDI Sync (`src/core/`) *(Complete)*
- [x] Implement deterministic integer Bjorklund Euclidean rhythm generator (`E(k, n)` with rotation offset, 1–32 steps, static bitmasks) for 4 independent tracks (`src/core/euclid.c`).
- [x] Implement sample-accurate internal tempo generator (40–240 BPM, global swing, per-track `±35 ms` Dilla micro-timing with 1-step lookahead) and external USB-C MIDI 24 PPQN clock follower (`0xF8` Clock, `0xFA` Start, `0xFB` Continue, `0xFC` Stop) with IIR jitter smoothing and `500 ms` automatic failover (`src/core/clock_sync.c`, `src/core/sequencer.c`).
- [x] Implement pure C11 screenless gesture mapper and 8-channel PWM LED renderer (`src/core/ui_mapper.c`) with anti-clobber fader latching, bipolar Dilla nudge polarity meter, and 4-LED rotation/polymeter bar meters.
- [x] Add comprehensive host CTest unit tests (`test_euclid`, `test_clock_sync`, `test_sequencer`, `test_ui_mapper`, `test_core_cpp_compat`).

### Milestone 3 — Pure C11 4-Voice Drum DSP Synth, Master FX Bus (`src/dsp/`) & I2S0 48 kHz Audio Integration *(Complete)*
- [x] Implement 4 statically allocated C11 drum voices at 48 kHz (`src/dsp/drum_voices.c`):
  - **Track 1 (Kick):** Pitch-envelope sine/triangle oscillator (Flash LUT) + transient phase-distortion click + cubic/wavefold soft-clip drive.
  - **Track 2 (Snare / Rimshot Morph):** Dual body/rim resonators + `xorshift32` noise through Cytomic TPT SVF with continuous Rimshot (`0.0`) ↔ Snare (`1.0`) morphing.
  - **Track 3 (Hi-Hat):** 6-oscillator inharmonic metallic square cluster + resonant HP Cytomic TPT SVF + continuous Closed (`0.0`) ↔ Open (`1.0`) decay morph.
  - **Track 4 (Perc):** 2-Op phase-modulation FM + Flash LUT West-Coast wavefolder synth.
- [x] Implement stereo Master Performance FX bus (`src/dsp/master_fx.c`): selective Dub Ping-Pong Delay send, tempo-synced Beat-Repeat/Stutter circular looper with 64-frame boundary crossfade, DJ LP/HP Cytomic TPT SVF isolator, and ZOH Bitcrusher + master soft-limiter.
- [x] Wire `src/hal/sp1_hal_zephyr.c` and `app/` to standalone 48 kHz I2S0 EasyDMA streaming (`CS42L42` + `TAS2505`) with Cortex-M4F FPU Flush-To-Zero (`FPSCR.FZ/DN`).
- [x] Verify DSP stability (NaN/Inf/denormal/clipping checks) and host WAV renders (`test_drum_voices`, `test_master_fx`, `test_dsp_cpp_compat`).

### Milestone 4 — Zephyr ARM Build, Cortex-M4F DWT Cycle Profiling & Public User Manual *(Complete)*
- [x] Validate all SP-1 "Big Five" safety gates (`CONFIG_USE_DT_CODE_PARTITION=y`, `slot0_partition` linked at `0x00020000`, watchdog feeds, `k_sys_fatal_error_handler()` cold reboot override, `SYSTEM_OFF` codec/oscillator/LED teardown, `T1+T4` bootloader recovery).
- [x] Build production `build/zephyr/zephyr.bin` (`FLASH: 217,336 B / 23.79%`, `SRAM: 104,708 B / 39.94% <= 128 KB`) with zero compiler warnings under Zephyr `v4.3.1` + SDK `0.17.4` and publish verified binaries via GitHub Actions CI & GitHub Releases for Web Serial flashing via `solderless.engineering`.
- [x] Add hardware DWT `CYCCNT` cycle-counter instrumentation (`sp1_audio_cycle_stats_t` in `src/hal/`) and host benchmark verification (`tests/test_cycle_budget.c`) confirming worst-case 4-voice + full Master FX load stays within `<= 55%` (`47.3%` avg / `48.7%` peak of `128,000` cycles/block, zero `__aeabi_d*` soft-float promotions).
- [x] Publish the open-source landing page ([`README.md`](../README.md)) and comprehensive Screenless Musician's User Manual ([`docs/USER_MANUAL.md`](USER_MANUAL.md)).
