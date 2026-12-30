# `takt` — SP-1 Standalone Multi-Flavor Drum, Dub Techno & Lo-Fi Hip-Hop Firmware

> [!NOTE]
> **Early Alpha — Active Community Firmware:** `takt` is an open-source, MIT-licensed instrument for the Teenage Engineering SP-1 (unaffiliated with Teenage Engineering). Check the [**Interactive Site, Audio Demos & Flashing Guide**](https://davidlwarner.github.io/takt/) before flashing.

`takt` transforms the **Teenage Engineering Stem Player (SP-1)** (Nordic nRF52840 @ 64 MHz ARM Cortex-M4F, 1 MB Flash, 256 KB SRAM) into a zero-heap, standalone 48 kHz hardware synthesizer and sequencer, shipping in **three purpose-built flavors** defined declaratively in [`flavors.json`](flavors.json):

- **`takt-drum` (`takt-drum.bin`):** 5-mode Bjorklund Euclidean drum machine, 3-voice C11 drum synthesizer + **303-style Acid Bass** on Track 4, 4 curated kits, live **Jamaican Dub Siren**, 24 PPQN USB-C MIDI clock master/follower, and tape-gliding stereo performance FX + beat-repeat stutters.
- **`takt-dub` (`takt-dub.bin`):** 5-mode dub techno console centered on **4-note dub chord stabs** (4 synth engines, 6 voicings), a **root-locked side-chained sub bass**, vinyl/tape surface texture, and a **4-line cross-routable `6 kHz` tape delay matrix (`A–D`)** with one-handed **Live Dub Moves** (`Throw`, `Freeze`, `Reverse`, `Purge`).
- **`takt-hiphop` (`takt-hiphop.bin`):** 5-mode SP-303/404 lo-fi hip-hop beatbox featuring **Kick/808**, **Boom-Bap Snare/Rim**, **Swung Hat/Shaker**, and **4-Bar Jazz/Lo-Fi Chords** (*Rhodes / Wurlitzer / Tape Brass / Organ* + optional Root Bass layer) playable as live **MPC Chop Pads**, ±35 ms J Dilla micro-timing pocket + `50–70%` MPC swing, and a `48 KB` SP-303/404 FX bus (**Momentary Vinyl Brake**, **DJFX Looper**, **Vinyl Sim Pump**, **12-Bit Grit**, **Wow/Flutter**, **Crackle**, and **Warm Tape Echo**).

> **Interactive Manuals & Flashing Walkthrough:** Visit [**davidlwarner.github.io/takt**](https://davidlwarner.github.io/takt/), or browse the markdown docs directly: [`docs/USER_MANUAL.md`](docs/USER_MANUAL.md) (`takt-drum`), [`docs/DUB_USER_MANUAL.md`](docs/DUB_USER_MANUAL.md) (`takt-dub`), [`docs/HIPHOP_USER_MANUAL.md`](docs/HIPHOP_USER_MANUAL.md) (`takt-hiphop`), [`docs/FLAVOR_ROADMAP.md`](docs/FLAVOR_ROADMAP.md), and [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md).

---

## Key Features

- **4-Track Multi-Speed Bjorklund Euclidean Sequencer (`src/core/`):**
  - Independent `E(k, n, rot)` Euclidean generators on Tracks 1–4 with polymeter step lengths (`n = 1..32`, default `16`), pulse densities (`k = 0..n`), rotations (`rot = 0..n-1`), **per-track clock speeds (`0.25x`, `0.5x`, `1x`, `2x`)**, and **per-track hit probability (`0..100%`)**.
  - **Global 16th-Note Swing (`50%..70%`)** + **Per-Track J Dilla Micro-Timing Nudge (`-35.0 ms .. +35.0 ms`)** evaluated via sample-accurate lookahead rings + **momentary `±6%` DJ Tempo Bend**.
- **`takt-drum` — 4-Voice Pure C11 Drum + 303 Acid Synth & Dub Siren @ 48 kHz (`src/dsp/drum_voices.c`):**
  - **Track 1 — Kick / Sub (GM `36`):** Flash LUT sine/triangle oscillator, exponential pitch sweep, phase-distortion punch, and soft-clip + West-Coast wavefold drive.
  - **Track 2 — Snare / Rimshot Morph (GM `38`):** Dual body/rim resonators + `xorshift32` noise through a Cytomic TPT SVF (`0.0` woody Rimshot ↔ `1.0` crisp Snare).
  - **Track 3 — 6-Oscillator Metallic Hi-Hat (GM `42`):** 6 inharmonic square oscillators + resonant HP Cytomic TPT SVF (`0.0` Closed ↔ `1.0` Open decay).
  - **Track 4 — 303-Style Acid Bass (Ch 2 Melodic):** PolyBLEP Saw/Square oscillator into an 18 dB/oct diode-style TPT resonant filter with pre-filter overdrive, `~60 ms` legato Slide, Accent sweep, and automatic Kick side-chain ducking.
  - **4 Curated Synth Kits + 4-Ch Mixer Strips** (Level, Stereo Pan, Dub Delay Send, and 1-pole TPT LP/HP Tone Filter) + **Live Dub Siren** (`Function` hold during playback).
- **`takt-dub` — Dub Techno Synth & 4-Line Tape Delay Matrix (`src/dsp/dub_voices.c`, `src/dsp/dub_delay.c`):**
  - **4-Voice Dub Engine:** Side-chain Dub Kick, 4-note Dub Chord Stab (`VA Saw`, `2-Op FM Glass`, `Organ/Sine`, `Wavefold`; 6 voicings `m7..m11`), Root-Locked Sub Bass, Rim↔Hat↔Shaker morph percussion, and vinyl/tape Surface generator.
  - **4-Line `6 kHz` Tape Delay Matrix (`48.0 KB` static SRAM):** Up to `4.10 s` chained across 5 routing topologies (`Chain`, `Stereo Parallel`, `Ping-Pong Pairs`, `Matrix/Star`, `Isolated`) and 4 ratio spreads, plus live `Throw`, `Hold/Freeze`, `Reverse`, and `Purge`.
- **`takt-hiphop` — SP-303/404 Lo-Fi Beatbox (`src/dsp/hiphop_voices.c`, `src/dsp/hiphop_fx.c`):**
  - **4-Voice Lo-Fi Engine:** Dusty Kick↔808 Boom (with side-chain pump envelope), velocity-responsive Boom-Bap Snare↔Clap↔Rim, choked Swung Hat↔Shaker, and 4-note Dusty Lo-Fi Chords (*Rhodes EP*, *Wurlitzer Bite*, *Tape Brass*, *Lo-Fi Organ* + optional `-1 oct` Root Bass Layer) across 6 four-bar jazz progressions & live Mode 2 MPC Chop Pads.
  - **48 KB SP-303/404 Master FX Bus:** `32 KB` `24 kHz` stereo buffer powering **Momentary Vinyl Brake / Tape-Stop**, pitch-droppable **DJFX Looper**, and **Cassette Wow & Flutter**, plus `16 KB` `8 kHz` **Warm Tape Echo**, **SP-303 Vinyl Sim Compressor**, **12-Bit Grit**, **Vinyl Crackle/Hiss**, and **Warm DJ Isolator**.
- **`takt-drum` Stereo Master Performance FX Bus (`src/dsp/master_fx.c`):**
  - **Tape-Style Pitch-Gliding Dub Ping-Pong Delay (`16.0 KB` static SRAM):** `4,096`-sample/tap stereo ping-pong tape delay (`8 kHz` `6x` warm tape decimation) with **continuous fractional Doppler pitch-shift glide** while moving `F3` that magnetically locks into **`1/32`, `1/16`, `dotted 1/16`, `1/8`, `dotted 1/8`, or `1/4`** tempo divisions.
  - **Tempo-Synced Beat-Repeat / Stutter Looper (`32.0 KB` static SRAM):** `8,192`-frame circular stereo buffer supporting momentary `1/8`, `1/16`, `1/32`, and `1/64` ratchets with 64-frame clickless boundary crossfading.
  - **DJ Resonant Cytomic TPT SVF Isolator** + **ZOH Sample-Rate Decimator / Bitcrusher** + **Master Soft-Clipper**.

---

## 5-Mode Screenless Control & Dual 4-LED Cheat Sheet (`takt-drum`)

- **`Vol-` / `Vol+`:** **100% Standalone Master Volume** (`±8` steps, `0..127`, `800 ms` vertical Side LED HUD, zero button combinations).
- **`Play`:** **Master Transport Start / Stop** (never used in chords due to `AIN0` resistor-ladder physics).
- **Short-Press `Function (••)` (`< 200 ms`):** Cycles **`Mode 1 → Mode 2 → Mode 3 → Mode 4 → Mode 5 → Mode 1`** and shows a **Mode Toast** on the **4 Side LEDs** (`1.2 s` solid + `2x` blinks; Mode 5 lights **Side LEDs `1 + 4`**).
- **Hold `Function (••)` While Playing:** Suppresses power-off and activates each flavor's live performance overlay (**Dub Siren** in `takt-drum`, **Live Dub Moves** in `takt-dub`, **SP-404 Live MFX** in `takt-hiphop`). While **Stopped**, a `3.0 s` hold enters graceful `SYSTEM_OFF`.

| Mode (Side LED) | Unshifted `F1–F4` | Tap `T1–T4` | `RWD (<<)` / `FWD (>>)` | `Hold T_x + F1 .. F4` |
|---|---|---|---|---|
| **1. Pattern** *(LED 1)* | Track 1–4 Euclidean Hits (`0..n`) | Mute Toggle | Global Swing (`±2%`, `50–66%`) | `F1`: Speed (`0.25x..2x`) · `F2`: Rotation · `F3`: Dilla Offset (`±35 ms`) · `F4`: Length (`1..32`) |
| **2. Track** *(LED 2)* | Track 1–4 Mix Level | Mute Toggle | Master Tempo (`±2 BPM` tap / `±5` hold) | `F1`: Tone (`LP↔Flat↔HP`) · `F2`: Stereo Pan · `F3`: Delay Send · `F4`: Hit Probability |
| **3. Sound Edit** *(LED 3)* | Voice 1–4 Character Macro | Live Pad Audition | Cycle 4 Synth Kits | Deep 4-Parameter Voice Synthesis (`Kick`, `Snare/Rim`, `Hat`, `303 Acid`) |
| **4. Performance** *(LED 4)* | `F1`: DJ Filter · `F2`: Bitcrusher · `F3`: Tape Delay Time · `F4`: Delay Wet/FB | *(Hold)* `1/8 .. 1/64` Stutter (`F1–F4` stay live!) | *(Hold)* `±6%` DJ Tempo Bend | `F1–F4` sweep Master FX live over held `T1–T4` stutter ratchets |
| **5. Acid Mode** *(LEDs 1+4)* | Live 303 `Cutoff`, `Res`, `Env Mod`, `Decay` | `T1` Mutate · `T2` Regen · `T3` Saw/Sq · `T4` Mute | Transpose Root (`±1` st, `C1..C3`) | `Hold T1`: Root/Scale/Oct/Density · `Hold T2`: Wave/Accent/Drive/Gate |

### Dual 4-LED Display Summary
- **4 Side LEDs (`Play 1..4`):** `800 ms` Volume HUD → `1.68 s` Mode Toast (`1.2 s` solid + `2x` blink) → Quarter-Note Beat Chaser (playing) → `3.0 s` Battery Level Bar (boot/stop/USB, breathing while charging) → Dim Active-Mode Glow (`48/255`).
- **4 Track LEDs (`Track 1..4`):** Temporary parameter meters (`UNBALANCED_BAR`, `MIDDLE_BALANCED`, `BASE2_COUNTER`, `DISCRETE_SELECT`) → Active Overlay Animation (Dub Siren / Dub Moves / Vinyl Brake & DJFX) → Trigger Flashes / Echo Energy / Active Chord Slot.

---

## Web Serial Flashing & `T1+T4` Bootloader Recovery Guide

The SP-1 includes a factory hardware bootloader in protected flash (`0x00000..0x1FFFF`). `takt` always links into `slot0_partition` at **`0x00020000`** (`CONFIG_USE_DT_CODE_PARTITION=y`), so the factory bootloader is never touched:

1. **Power off your SP-1:** Stop playback (`Play`), then hold **`Function (••)`** for 3 seconds until the LEDs fade out into `SYSTEM_OFF`.
2. **Enter `T1+T4` Bootloader Mode:** Hold **`Track 1 (T1)` + `Track 4 (T4)`** while plugging in USB-C until all 4 corner Track LEDs illuminate solid.
3. **Download firmware (`takt-drum.bin`, `takt-dub.bin`, or `takt-hiphop.bin`):** Grab any flavor binary from [**GitHub Releases**](https://github.com/davidlwarner/takt/releases) or download the `takt-<flavor>-firmware` artifact from the latest passing [**GitHub Actions CI**](https://github.com/davidlwarner/takt/actions/workflows/ci.yml) run.
4. **Flash via Web Serial:** Open [`https://solderless.engineering`](https://solderless.engineering) in Chrome or Edge, connect over Web Serial, and flash your chosen `takt-<flavor>.bin`.

---

## Offline WAV/MIDI Simulators & Zephyr ARM Builds

```bash
# Host C11/C++17 31-suite CTest harness + offline WAV/MIDI simulators (all flavors)
CC=gcc CXX=g++ cmake -S tests -B build-host
cmake --build build-host -j
ctest --test-dir build-host --output-on-failure

./build-host/sp1_sim        --wav build-host/drum.wav   --duration-ms 8000 --bpm 124 --fx-showcase
./build-host/sp1_dub_sim    --wav build-host/dub.wav    --duration-ms 8000 --kit 0
./build-host/sp1_hiphop_sim --wav build-host/hiphop.wav --duration-ms 10000 --kit 1 --demo-mfx

# Zephyr v4.3.1 + Zephyr SDK 0.17.4 ARM firmware builds (driven by flavors.json; do NOT pass -DSNIPPET=cdc-acm-console)
west build -b stem_player . --build-dir build-drum   -p auto -- -DSP1_APP=drum
west build -b stem_player . --build-dir build-dub    -p auto -- -DSP1_APP=dub
west build -b stem_player . --build-dir build-hiphop -p auto -- -DSP1_APP=hiphop
```

---

## Cortex-M4F Memory & Real-Time Cycle Footprint

Built with **Zephyr `v4.3.1`** + **Zephyr SDK `0.17.4`** (`arm-zephyr-eabi-gcc 12.2.0`, `-O2`, `-mcpu=cortex-m4 -mfpu=fpv4-sp-d16 -mfloat-abi=hard`, `CONFIG_NRF_ENABLE_ICACHE=y`):

| Metric | Measured Value | Hardware Capacity / Budget | Utilization | Headroom Remaining |
|---|---:|---:|---:|---:|
| **Engine Static Structures (`synth + fx + seq + ui`)** | **`51,004 B`** (`49.81 KB`) | `32 KB` stutter + `16 KB` `8 kHz` tape delay | **`38.91%` of `128 KB` gate** | Zero heap allocation |
| **Total Firmware Static `SRAM` (`data + bss`)** | **`~114 KB`** (`< 117 KB`) | `256 KB` (`262,144 B`, CI gate `<= 128 KB`) | **`~44.5%` of `256 KB`** | `> 140 KB` SRAM free |
| **Worst-Case Audio Cycle Load (96 frames / `2.0 ms`)** | **`64,850` avg / `65,784` peak cyc/block** | `128,000` cyc/block @ 64 MHz (`<= 55%` / `70,400` target) | **`50.7%` avg / `51.4%` peak** | `> 48%` CPU headroom |

---

## License & Attribution

Released under the **MIT License** — see [`LICENSE`](LICENSE). Built upon the work of [`ericlewis/sp1-midi`](https://github.com/ericlewis/sp1-midi), [`timknapen/SP-1-dev`](https://github.com/timknapen/SP-1-dev), [`chattock/sp1-tape-looper`](https://github.com/chattock/sp1-tape-looper), [`Worldwave/Wakes`](https://github.com/Worldwave/Wakes), and The Zephyr Project (see [`ATTRIBUTION.md`](ATTRIBUTION.md)).
