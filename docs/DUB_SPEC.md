# `takt-dub` — Dub Techno Firmware Design Spec for the SP-1

An alternate firmware concept for the **Teenage Engineering Stem Player (SP-1)** inspired by [**Soft Wax**](https://rastapopolix.github.io/soft-wax/) (M-VAVE FM-1) and built directly on `takt-drum`'s pure C11 architecture, verified nRF52840 HAL, and strict zero-heap real-time contract.

> [!NOTE]
> **Status:** Ready for implementation (design spec locked). Based on the verified baseline in [`docs/ARCHITECTURE.md`](ARCHITECTURE.md), [`src/hal/hal_controls.h`](../src/hal/hal_controls.h), and [`.gemini/skills/sp1-hardware-map/SKILL.md`](../.gemini/skills/sp1-hardware-map/SKILL.md).

---

## 1. Core Concept & Soft Wax Translation

Where `takt-drum` is a punchy **Euclidean drum machine + 303 acid bass + stereo ping-pong FX box**, **`takt-dub`** flips the instrument's center of gravity to **deep, hypnotic dub techno**:

- **The Chord Stab is the lead voice:** minor 7th, minor 9th, sus4, and quartal stacks through a dark resonant filter, playable from the pads, an offbeat Euclidean/skank groove, or incoming USB-C MIDI notes.
- **The 4-Line Delay is the second instrument:** inspired by Soft Wax / Xaoc Samarkanda, four cross-routable `6 kHz` tape delay lines (`A, B, C, D`, `1,024 ms`/line) sit inside the same `48 KB` SRAM budget that `takt-drum` spent on `32 KB` stutter + `16 KB` delay.
- **Tactile Dub Moves under one hand:** holding `Function (••)` during playback turns the SP-1 into a live dub console (**Throw**, **Hold/Freeze**, **Reverse**, **Purge**, plus **Speed/Pitch**, **Feedback**, **Echo Cutoff**, and **Surface**).
- **The 8 LEDs act as the "screenless record":** in the Dub/Home mode, the 4 Track LEDs glow with live **echo energy across lines `A–D`**, pulsing as stabs carve marks into the delay loops and slowly fade away.

| Soft Wax (FM-1) | `takt-dub` (SP-1) |
|---|---|
| One chord voice (VA/FM/organ/wavefold) | Track 2: 4-note paraphonic **Dub Chord Stab** (`m7`, `m9`, `sus4`, `quartal`, `dim7`, `min11`) |
| Sub-bass line locked to chord root | Track 3: **Sub Bass** (root-locked, legato slide, soft clip, kick side-chain ducked) |
| Light drums (kick, rim/snare, hats/perc) | Track 1: **Dub Kick** (ducking source) + Track 4: **Rim / Hat Percussion** morph |
| 4 routable delay lines (Samarkanda-style) | 4 mono `6 kHz` cross-routable delay lines (`A–D`, `1,024 ms`/line = `4.1 s` total) |
| Black-key dub moves (Throw/Hold/Rev/Speed/Purge) | `Fn + T1..T4` (Throw, Hold, Reverse, Purge) + `Fn + F1..F4` (Echo Macro Ride) |
| Surface (vinyl crackle, tape hiss, wow) | Lightweight `xorshift32` crackle/hiss generator + `0.3–1.2 Hz` tape wow LFO |
| Screen (record with 4 grooves) | 4 Track LEDs show live echo energy per line `A–D` + parameter HUDs; 4 Side LEDs show mode/beat/HUD |

---

## 2. System Architecture

Reuses `takt-drum`'s clean three-layer split (`src/core/`, `src/dsp/`, `src/hal/`) with zero Zephyr dependencies in DSP/core and zero dynamic allocation.

```mermaid
flowchart LR
    subgraph Core["src/core/ (Pure C11, zero heap)"]
        CLK["clock_sync.c (reused 24 PPQN)"]
        EUC["euclid.c (reused Bjorklund)"]
        SEQ["dub_seq.c (Groove + Root-Locked Sub + Chord Voicing)"]
        UI["dub_ui_mapper.c (5-Mode Gesture Mapper + Dual 4-LED HUD)"]
    end

    subgraph DSP["src/dsp/ (Pure C11 @ 48 kHz)"]
        KICK["Track 1: Dub Kick (side-chain env)"]
        CHORD["Track 2: 4-Note Dub Chord Stab"]
        SUB["Track 3: Sub Bass (ducked)"]
        PERC["Track 4: Rim / Hat Perc Morph"]
        SURF["Surface: Vinyl Crackle + Hiss"]
        DLY["dub_delay.c: 4-Line Cross-Routed Tape Matrix (A, B, C, D) + Wow + Moves"]
    end

    subgraph HAL["src/hal/ (Unchanged from takt-drum)"]
        AUDIO["I2S0 EasyDMA 48 kHz (CS42L42 + TAS2505)"]
        CTRL["SAADC Faders + AIN0/1 Ladders + Fn GPIO"]
        LEDS["PWM2 Track LEDs + PWM3 Play LEDs"]
        MIDI["USB-C MIDI UMP (Clock + Notes + CC)"]
    end

    CLK --> SEQ
    EUC --> SEQ
    SEQ -->|"sample-accurate triggers + notes"| DSP
    KICK -.->|"side-chain ducking"| CHORD
    KICK -.->|"side-chain ducking"| SUB
    CHORD --> DLY
    PERC --> DLY
    SURF --> DLY
    DLY --> AUDIO
    CTRL --> UI --> SEQ
    UI --> DSP
    UI --> LEDS
    MIDI <--> CLK
```

---

## 3. 4-Voice Synthesis Engine (`src/dsp/dub_voices.{h,c}`)

All voices reuse `takt-drum`'s existing inline primitives from [`drum_voices.h`](../src/dsp/drum_voices.h): `k_sine_lut_256`, `k_wavefold_lut_256`, `sp1_soft_clip()`, `sp1_xorshift32_noise()`, and `sp1_svf_t` (Cytomic TPT SVF).

### Track 1 — Dub Kick (`sp1_dub_kick_t`)
- **Topology:** Sine/triangle phase-accumulated body with exponential pitch drop + subtle click transient + soft-clip drive + gentle 1-pole low-pass for "warm Berlin thump" to "driven Basic Channel punch".
- **Side-chain bus:** Outputs a `kick_duck_env` follower `[0.0f..1.0f]` per sample (fast attack, tempo-scaled release `~120–320 ms`) to gently duck the **Chord Stab**, **Sub Bass**, and **Delay Wet Return**.
- **4 Voice Params:** `p0` Tune (`36–70 Hz`) · `p1` Decay (`80–450 ms`) · `p2` Punch / LP Cutoff · `p3` Drive.

### Track 2 — Dub Chord Stab (`sp1_dub_chord_t`)
- **Topology:** 4-note paraphonic/stacked oscillator bank (4 × `uint32_t` phase accumulators) sharing a **stereo Cytomic TPT SVF** (LP/BP blend, `Q` up to `8.0`) + exponential stab filter envelope + anti-click VCA envelope.
- **Engine Modes (4 discrete timbres via `p3` or preset):**
  1. `VA Saw Stack` — warm detuned sawtooth chord (classic Basic Channel / Maurizio)
  2. `2-Op FM Glass` — subtle sine PM ratio (`1:2` / `1:3`) for metallic Detroit/dub stabs
  3. `Organ / Sine Stack` — hollow additive chord with soft-clip warmth
  4. `Wavefold Warm` — triangle/sine stack lightly folded through `k_wavefold_lut_256`
- **Voicing Set (`6` voicings, root-relative semitone offsets):**
  - `Minor 7` (`0, 3, 7, 10`) · `Minor 9` (`0, 3, 7, 14`) · `Sus4` (`0, 5, 7, 12`) · `Quartal` (`0, 5, 10, 15`) · `Dim7` (`0, 3, 6, 9`) · `Minor 11` (`0, 3, 7, 10, 17` → top 4 voiced with spread)
- **Spread / Inversion:** Rotates lowest note up an octave (`+12`) and applies subtle stereo detune/pan spread across odd/even chord tones for instant wide space before hitting the delay.
- **4 Voice Params:** `p0` Filter Cutoff · `p1` Stab Decay / Gate · `p2` Resonance + Env Mod · `p3` Engine / Harmonics.

### Track 3 — Sub Bass (`sp1_dub_sub_t`)
- **Topology:** Pure LUT sine + blendable warm triangle/overtone + `sp1_soft_clip()` harmonic glue + ~`35 Hz` DC/rumble HPF + legato slide (reusing `bass303_seq` glide math).
- **Harmonic Lock:** Automatically tracks the chord's **root note** (in `C1–B2`), with a locked rhythmic phrase that repeats until you ask to **Mutate** or **Regenerate** (matching Soft Wax's locked sub-bass idea).
- **4 Voice Params:** `p0` Tone / Saturation · `p1` Decay / Gate · `p2` Slide / Glide · `p3` Duck Depth (side-chain from Kick).

### Track 4 — Rim / Hat Percussion (`sp1_dub_perc_t`)
- **Topology:** Continuous morph from dry woody **Rimshot / Woodblock** (`0.0`, dual resonant pings) → crisp **Offbeat Dub Hi-Hat** (`0.5`, metallic cluster + HP SVF) → airy **Shaker / Filtered Noise Tick** (`1.0`, band-passed `xorshift32` burst).
- **Default Routing:** Pre-sent generously into the 4-line delay (`~0.45`) so sparse rimshots and offbeat ticks blossom into cascading dub polyrhythms.
- **4 Voice Params:** `p0` Pitch / Tune · `p1` Morph (Rim ↔ Hat ↔ Shaker) · `p2` Decay · `p3` Filter Cutoff.

### Surface Generator (`sp1_dub_surface_t`)
- **Vinyl Crackle:** Sparse `xorshift32` impulse ticks passed through a gentle 1-pole HP/LP pair (`~1.5 kHz–5 kHz` character) for warm record dust without harsh digital clicks.
- **Tape Hiss:** Quiet band-limited pink-ish noise floor (`-48 dB` to `-28 dB` scaled by Surface fader).
- **Tape Wow:** Slow sine/triangle LFO (`0.3–1.2 Hz`) gently modulating the 4 delay read heads (up to `±4 ms` pitch drift) for hypnotic analog cassette/dubplate wobble.

---

## 4. 4-Line Cross-Routed Delay Matrix (`src/dsp/dub_delay.{h,c}`)

Replaces `takt-drum`'s `32 KB` stutter looper + `16 KB` ping-pong delay with a **dedicated `48 KB` 4-line dub delay matrix**.

### Buffer Geometry & SRAM
- **4 mono lines (`A`, `B`, `C`, `D`):** `6,144 × int16_t` samples each = `12,288 B` per line = **`49,152 B` (`48.0 KB`) total static SRAM** (identical total memory footprint to `takt-drum`!).
- **Warm Tape Clock:** `6 kHz` (`8×` decimation from `48 kHz`), giving **`1,024 ms` max delay per line** (`4.10 s` chained) with linear-interpolated fractional read heads for clickless Doppler pitch glide, darker vintage tape character, and tape wow.
- **Per-Line Feedback Path:** Read → **1-pole LPF (Echo Darkening)** → **Resonant TPT SVF coloration (optional shared/paired)** → **`sp1_soft_clip()` tape saturation** → cross-routing matrix → write back to line buffer.

### 5 Cross-Routing Topologies (`SP1_DUB_ROUTE_*`)
1. **Chain:** `A → B → C → D → A` (long evolving dub spiral)
2. **Stereo Parallel:** `A/C` left, `B/D` right, gentle cross-feedback
3. **Ping-Pong Pairs:** `A ↔ B` (tight rhythm) + `C ↔ D` (cavern wash)
4. **Matrix / Star:** Each line feeds its next neighbor (`0.7`) + opposite line (`0.3`)
5. **Isolated:** 4 independent mono/stereo-panned delay taps (no cross-bleed)

### Musical Time Ratios
A single base tempo division (`1/16`, `dot 1/16`, `1/8`, `dot 1/8`, `1/4`, `dot 1/4`) drives **Line A**, while **Lines B–D** follow curated rhythmic spread ratios (e.g., *Dub Classic* `1x, 1.5x, 2x, 3x`; *Golden* `1x, 1.25x, 1.62x, 2x`; *Tight* `1x, 1x, 1.5x, 2x`; *Half-Time* `1x, 2x, 3x, 4x`). Moving the time fader smoothly glides the read heads with authentic tape Doppler pitch bend, then magnetically locks onto the nearest tempo division after `120 ms`.

### Live Dub Moves
| Move | Behavior |
|---|---|
| **THROW** | Momentary boost: opens Chord Stab + Perc delay sends to `100%` and nudges global feedback up `+0.18` so the current stab rings out into the cavern, then smoothly returns on release. |
| **HOLD / FREEZE** | Locks write-enable off on **Line A** (or all 4 lines when held longer / shifted) so the captured echo loops infinitely while new stabs play dry or through remaining lines. Supports playback **Speed** (`0.5×` = -1 oct, `1×`, `1.5×` = +5th, `2×` = +1 oct). |
| **REVERSE** | Reverses the read-head step direction across active/held line(s) for backwards tape swells (with short crossfade ramp at wraparound to stay click-free). |
| **PURGE** | Smoothly fades all 4 buffers to zero over `~40 ms` (2,000 frames) and clears active energy meters—instant silence with zero clicks. |

---

## 5. SP-1 Hardware-Safe Control Map & Dual 4-LED HUD

Respects every verified SP-1 hardware constraint from [`sp1-hardware-map`](../.gemini/skills/sp1-hardware-map/SKILL.md):
- **`Vol-` / `Vol+`**: 100% standalone Master Volume (`±8`, `800 ms` vertical Side LED HUD, zero chords).
- **`Play`**: Standalone Start / Stop (never used in chords due to `AIN0` resistor-ladder dominance).
- **Short-press `Function (••)` (`< 200 ms`)**: Cycles **Modes 1 → 2 → 3 → 4 → 5 → 1** with Side LED Mode Toast (`1.2 s` solid + `2×` blink).
- **Hold `Function (••)` while Playing (`>= 200 ms`)**: Activates the **Live Dub Moves Overlay** (instead of powering off!).
- **Hold `Function (••)` while Stopped (`>= 3.0 s`)**: Graceful `SYSTEM_OFF`.
- **Anti-clobber fader latch**: Mode/track entry latches `mode_entry_raw[]` and requires `Δ >= 64` (~1.6%) before taking over, preventing SAADC jitter jumps.

### 5-Mode Control Matrix

| Mode (Side LED) | Unshifted `F1–F4` | Tap `T1–T4` | `RWD (<<)` / `FWD (>>)` | `Hold T_x + F1..F4` |
|---|---|---|---|---|
| **1. DUB (Home)** *(LED 1)* | `F1`: Feedback · `F2`: Echo Cutoff · `F3`: Drive / Res · `F4`: Wet Return | Mute Toggle (`Kick / Chord / Sub / Perc`) | Cycle Delay **Route** (5 topologies) | `F1`: Line Time Base · `F2`: Ratio Spread · `F3`: Surface (Crackle/Hiss) · `F4`: Tape Wow |
| **2. CHORD & SUB** *(LED 2)* | `F1`: Chord Cutoff · `F2`: Stab Decay · `F3`: Chord Root (`C..B`) · `F4`: Chord Voicing (`m7..m11`) | `T1`: Stab Audition · `T2`: Mutate Sub · `T3`: Regen Sub · `T4`: Invert/Spread | Transpose Root (`±1` semitone) | `F1`: Engine (VA/FM/Org/Fold) · `F2`: Env Mod/Res · `F3`: Sub Octave/Grid · `F4`: Sub Density/Slide |
| **3. GROOVE** *(LED 3)* | `F1–F4`: Track 1–4 Euclidean Hits (`0..n`) | Mute Toggle | Global Swing (`50–66%`) | `F1`: Speed (`0.25×..2×`) · `F2`: Rotation · `F3`: Dilla Offset (`±35 ms`) · `F4`: Length (`1..32`) |
| **4. MIXER** *(LED 4)* | `F1–F4`: Track 1–4 Mix Level | Mute Toggle | Master Tempo (`±2 BPM` tap / `±5` hold) | `F1`: Tone (`LP↔Flat↔HP`) · `F2`: Stereo Pan · `F3`: Delay Send · `F4`: Hit Probability |
| **5. VOICE EDIT** *(LEDs 1+4)* | `F1`: Kick Punch · `F2`: Chord Engine · `F3`: Sub Tone · `F4`: Perc Morph | Live Pad Audition (`T1–T4`) | Cycle **4 Dub Kits** *(Warm Berlin, Underwater, Tape Dubplate, Industrial)* | Deep 4-Param Voice Edit (`p0..p3` for held track) |

### Live Dub Moves Overlay (`Hold Function` while Playing)
- **`Fn + T1`**: **THROW** (momentary full send + feedback swell)
- **`Fn + T2`**: **HOLD / FREEZE** (toggle Line A loop freeze; long-press freezes all 4 lines)
- **`Fn + T3`**: **REVERSE** (toggle backwards read-head direction)
- **`Fn + T4`**: **PURGE** (smooth ~40 ms buffer clear)
- **`Fn + F1`**: **Hold Loop Speed** (`0.5×` / `1×` / `1.5×` / `2×`)
- **`Fn + F2`**: **Echo Cutoff Ride** (quick dark sweep across all 4 lines)
- **`Fn + F3`**: **Tape Time Glide** (Doppler pitch bend across delay lines)
- **`Fn + F4`**: **Global Surface** (vinyl crackle + tape hiss swell)
- **`Fn + RWD / FWD`**: Momentary **`±6%` DJ Tape Tempo Bend**

### Dual 4-LED Visual Language ("The Screenless Record")
- **4 Track LEDs (`PWM2`):**
  - *Priority 1:* Temporary parameter meter (`UNBALANCED`, `MIDDLE_BALANCED`, `BASE2`, `DISCRETE`) for `600–900 ms` on edit.
  - *Priority 2:* Active **Dub Move** animation (HOLD = steady breathing glow on frozen line; REVERSE = backward chase; THROW = white-hot flash; PURGE = fast collapse).
  - *Priority 3 (in Mode 1 DUB):* Live **Echo Energy Meters** for Delay Lines **`A, B, C, D`**—bright when a stab hits, dimming smoothly like Soft Wax's wearing grooves!
  - *Priority 4 (other modes):* Per-track trigger flashes (`255` accent / `200` normal / `32` idle / `8` muted).
- **4 Side LEDs (`PWM3`):** Same proven priority stack as `takt-drum`: `800 ms` Volume HUD → `1.68 s` Mode Toast → Quarter-Note Beat Chaser → `3.0 s` Battery Bar → Dim Active-Mode Glow.

---

## 6. Sequencer, Groove Presets & MIDI (`src/core/dub_seq.{h,c}`)

- **4 Built-in Dub Kits / Grooves** (selectable via Mode 5 `RWD/FWD`):
  1. **Warm Berlin** (`118 BPM`, `C min7`, deep kick 4/4, `SKANK` offbeat chord stabs, rolling sub, sparse rim into Chain delay)
  2. **Underwater** (`112 BPM`, `F min9`, muted thump kick, `SPARSE` wide chord stabs, pedal sub, Matrix cavern delay)
  3. **Tape Dubplate** (`122 BPM`, `A sus4`, punchy dub kick, syncopated `ONE` chord throw, fifths sub, Ping-Pong Pairs + heavy Surface)
  4. **Industrial** (`126 BPM`, `D quartal`, driven kick, hypnotic Euclidean chord pulse, dark octave sub, Stereo Parallel + driven feedback)
- **Chord Groove Patterns:** `HAND` (manual pad/MIDI only), `SKANK` (offbeat 8ths), `SPARSE` (classic Berlin 2-3 hits/bar), `ONE` (single bar-1 stab left to echo), plus full Bjorklund `E(k, n, rot)` in Mode 3.
- **USB-C MIDI (reusing `hal_midi`):**
  - **IN:** 24 PPQN Clock/Start/Stop + live MIDI notes (plays the Dub Chord Stab at the incoming root; lowest note sets Sub root when playing chords).
  - **OUT:** 24 PPQN Clock/Start/Stop + Ch 1 (Kick/Perc drums), Ch 2 (Chord Stabs), Ch 3 (Sub Bass).

---

## 7. Static SRAM & Cortex-M4F Cycle Budget Estimates

Grounded directly in `takt-drum`'s measured Zephyr `v4.3.1` + SDK `0.17.4` footprint (`256 KB` SRAM, `128 KB` CI gate; `128,000` cyc/block @ 64 MHz for 96 frames / `2.0 ms`):

| Component | `takt-drum` (Measured) | `takt-dub` (Estimated) | Notes |
|---|---:|---:|---|
| Zephyr + BSP + `src/hal/` | `~62.4 KB` | `~62.4 KB` | Unchanged |
| `src/core/` (Seq + UI + Clock) | `1.2 KB` | `~1.3 KB` | Adds chord groove + dub-move state |
| `src/dsp/` Voices + Surface | `0.65 KB` | `~0.9 KB` | 4-note chord oscs + surface + duck env |
| `src/dsp/` Delay / FX Buffers | `48.2 KB` (`32+16`) | **`48.4 KB`** (`4×12`) | **Exact same SRAM budget**, no stutter buffer |
| **Total Static SRAM** | **`~114 KB`** | **`~113 KB`** | **~15 KB below `128 KB` CI gate; >142 KB free** |
| **Worst-Case Audio CPU (96 frames)** | `50.7%` avg / `51.4%` peak | **`~44–50%` est.** | 4-note chord shares 1 stereo SVF; delay runs @ `6 kHz` (`8×` decim) |

> [!TIP]
> Because the 4-line delay runs at `6 kHz` (only **12 delay-matrix ticks per 96-frame block**!) and the 4-note chord stab shares one stereo Cytomic TPT SVF instead of four per-voice filters, **`takt-dub` should comfortably stay inside the `<= 55%` real-time CPU budget (`70,400` cyc/block)**. We will verify this directly in `test_cycle_budget.c` on host and via `DWT->CYCCNT` on hardware/CI.

---

## 8. Confirmed Repository Strategy, Binary Naming & Phased Plan

### Confirmed Decisions
- **Build Layout:** Single `main` branch with a **separate build variant** (`-DSP1_APP=drum` default vs `-DSP1_APP=dub`), sharing `boards/`, `drivers/`, `subsys/`, `src/hal/`, `euclid.c`, and `clock_sync.c` automatically so hardware/SAADC/I2S/LED fixes never drift between the two firmwares.
- **Clean `app/main.cpp` Isolation:** Introduce a thin common engine adapter interface (e.g. `src/core/engine_api.h` with `sp1_engine_init()`, `sp1_engine_poll_ui()`, `sp1_engine_render_block()`, `sp1_engine_render_leds()`) and two small adapter files so `app/main.cpp` stays minimal and avoids `#ifdef` sprawl.
- **Clear Firmware Artifact Names:**
  - Zephyr outputs `zephyr.bin` by default, but we can give each variant a clear name using **`CONFIG_KERNEL_BIN_NAME="takt-drum"`** / **`CONFIG_KERNEL_BIN_NAME="takt-dub"`** (via per-variant Kconfig overlay `prj_dub.conf` or CMake) and/or rename during CI packaging.
  - CI & Releases publish **`takt-drum.bin`** (+ `takt-drum.bin.sha256`) and **`takt-dub.bin`** (+ `takt-dub.bin.sha256`) side by side, both linked safely into `slot0_partition` at **`0x00020000`** (`CONFIG_USE_DT_CODE_PARTITION=y`) for Web Serial flashing via `solderless.engineering`.
- **Delay Clock:** **`6 kHz` (`8×` warm tape decimation)**, `4 × 6,144 × int16_t` = **`1,024 ms` per line** (`4.10 s` chained), `48.0 KB` total SRAM.
- **Mode 1 (`DUB` Home) Track LEDs:** Live **echo energy meters across lines `A–D`** (Soft Wax-style wearing grooves), falling back to trigger flashes in the other modes.

### Build & Test Commands (Target Interface)
```bash
# Host C11/C++17 tests & offline WAV simulators (both variants)
CC=gcc CXX=g++ cmake -S tests -B build-host
cmake --build build-host -j
ctest --test-dir build-host --output-on-failure

# Zephyr ARM builds
west build -b stem_player . --build-dir build-drum -p auto -- -DSP1_APP=drum
west build -b stem_player . --build-dir build-dub  -p auto -- -DSP1_APP=dub
```

### Proposed Phases
1. **Phase 1 — 4-Line Cross-Routed Dub Delay (`src/dsp/dub_delay.{h,c}`):**
   - Implement `4 × 6,144` `int16_t` **`6 kHz` (`8×` decimated, `1,024 ms`/line)** tape lines, 5 routing topologies, ratio spread, wow LFO, soft-clip loop saturation, echo energy followers (`A–D`), and clickless **Throw / Hold (+Speed) / Reverse / Purge**.
   - Add `tests/test_dub_delay.c` (verify stability, zero NaN/Inf, routing topology isolation/feedback, Hold freeze, Reverse, Purge decay).
2. **Phase 2 — 4-Voice Dub Synth & Surface (`src/dsp/dub_voices.{h,c}`):**
   - Implement Dub Kick (with side-chain duck output), 4-note Dub Chord Stab (4 engines, 6 voicings, stereo SVF), root-locked Sub Bass, Rim/Hat Perc morph, and Vinyl Crackle / Tape Hiss generator.
   - Add `tests/test_dub_voices.c` (verify envelopes, ducking, chord voicings, zero clipping/denormals).
3. **Phase 3 — Sequencer & 5-Mode Dub UI Mapper (`src/core/dub_seq.{h,c}`, `src/core/dub_ui_mapper.{h,c}`):**
   - Implement the 4 Dub Kits, chord groove patterns (`HAND`, `SKANK`, `SPARSE`, `ONE`), locked/mutable Sub phrase, anti-clobber fader latch, `Fn` Dub Moves overlay, and Mode 1 echo-energy Track LED renderer.
   - Add `tests/test_dub_seq.c` and `tests/test_dub_ui_mapper.c`.
4. **Phase 4 — Engine Adapter, Offline Simulator (`sim/sp1_dub_sim.c`), Build Variant & CI:**
   - Add thin engine adapter separating `drum` vs `dub` from `app/main.cpp`.
   - Wire `-DSP1_APP=drum|dub` in `CMakeLists.txt` and `CONFIG_KERNEL_BIN_NAME` so builds produce `takt-drum.bin` and `takt-dub.bin` (with matching `.sha256` files) in `.github/workflows/ci.yml` and `release.yml`.
   - Add `sim/sp1_dub_sim.c` for offline 48 kHz `.wav` showcase rendering and a `dub` cycle-budget check confirming zero `-Wall -Wextra -Werror` warnings and SRAM `<= 128 KB`.
   - Add `docs/DUB_USER_MANUAL.md` once behavior is verified.
