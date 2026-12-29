# `takt-hiphop` — SP-303/404 Lo-Fi Beatbox Firmware Design Spec for the SP-1

An alternate firmware flavor for the **Teenage Engineering Stem Player (SP-1)** inspired by the **Roland SP-303 / SP-404**, **MPC3000**, and **J Dilla / Nujabes** beatmaking — built directly on `takt`'s pure C11 architecture, verified nRF52840 HAL, and strict zero-heap real-time contract.

> [!NOTE]
> **Status:** Design spec locked and under implementation. Built on the verified baseline in [`docs/ARCHITECTURE.md`](ARCHITECTURE.md), [`src/hal/hal_controls.h`](../src/hal/hal_controls.h), and [`src/core/engine_api.h`](../src/core/engine_api.h).

---

## 1. Core Concept & Musical Identity

Where `takt-drum` is a punchy Euclidean drum machine + 303 acid bassline and `takt-dub` is a deep 4-line dub techno console, **`takt-hiphop`** turns the SP-1 into a dusty, pocket-heavy **lo-fi boom-bap & SP-404 beatbox**:

- **Dilla Pocket & MPC Swing Front-and-Center:** Curated hip-hop step grooves with ghost-note velocities, global MPC swing (`50–70%`), per-track J Dilla micro-timing drag (`±35 ms` rush/lazy pocket), plus live Bjorklund Euclidean density morphing.
- **Dusty 4-Bar Jazz/Lo-Fi Chords + MPC Chop Pads:** Track 4 plays 4-note paraphonic lo-fi chords (*Rhodes EP*, *Wurlitzer Bite*, *Tape Brass*, *Lo-Fi Organ*) with an optional warm `-1 oct` **Root Bass Layer** through 6 curated 4-bar progressions (`ii–V–I–vi`, `i–VI–III–VII`, etc.). In Mode 2 (`CHORDS & CHOP`), tapping **`T1–T4`** triggers **Chords 1–4** of the active progression live like MPC/SP-404 sample chop pads.
- **48 KB SP-303/404 Master FX Bus:**
  - **`32 KB` Stereo Vinyl/Tape Buffer** (`8,192 × 2 × int16_t` @ `24 kHz` `2×` decimation = `341 ms` real-time, `> 600 ms` during deceleration) driving **Momentary Vinyl Brake / Tape-Stop**, **SP-404 DJFX Looper**, and **Cassette Wow & Flutter**.
  - **`16 KB` Warm Lo-Fi Tape Echo** (`4,096 × 2 × int16_t` @ `8 kHz` `6×` decimation = `512 ms`/tap) for dusty Rhodes tails and snare throws.
  - **Zero-SRAM Master Stages:** SP-303 **Vinyl Sim Compressor** (kick side-chain + bus pump), **12-bit / SP-1200 Grit Crusher**, **Vinyl Crackle + Cassette Hiss**, and **Warm DJ Isolator Filter** (`LP ↔ Flat ↔ HP`).
- **Tactile SP-404 Live MFX Deck (`Hold Function` while Playing):**
  - `Fn + T1`: Momentary **Vinyl Brake / Tape-Stop** (pitches smoothly to `0×` stop; spins up / snaps back on release)
  - `Fn + T2`: Momentary **SP-404 DJFX Looper** (`1/16` gritty beat repeat with live pitch drop)
  - `Fn + T3`: Momentary **Drum Drop** (mutes `T1–T3`, leaving chords & echo solo; slams drums back on release)
  - `Fn + T4`: Momentary **Tape Echo Throw** (floods snare & chords into high-feedback tape echo)
  - `Fn + F1..F4`: Live FX rides (Brake Speed/DJFX Pitch, Isolator Sweep, 12-bit Grit Swell, Vinyl Pump/Crackle Swell)

---

## 2. System Architecture

Reuses `takt`'s shared platform (`boards/`, `drivers/`, `subsys/`, `src/hal/`, `app/`, `src/core/euclid.c`, `src/core/clock_sync.c`, and shared LUT/SVF primitives in `src/dsp/drum_voices.{h,c}`) with zero Zephyr dependencies in `src/core/` or `src/dsp/` and zero dynamic allocation.

```mermaid
flowchart LR
    subgraph Core["src/core/ (Pure C11, zero heap)"]
        CLK["clock_sync.c (reused 24 PPQN)"]
        EUC["euclid.c (reused Bjorklund)"]
        SEQ["hiphop_seq.c (4-Bar Jazz Progressions + MPC/Dilla Grooves)"]
        UI["hiphop_ui_mapper.c (5-Mode SP-404 UI + Dual 4-LED HUD)"]
    end

    subgraph DSP["src/dsp/ (Pure C11 @ 48 kHz)"]
        KICK["Track 1: Dusty Kick / 808 Boom (side-chain env)"]
        SNARE["Track 2: Boom-Bap Snare / Clap / Rim"]
        HAT["Track 3: Swung Hat / Shaker"]
        CHORD["Track 4: 4-Note Lo-Fi Chords + Root Bass Layer"]
        FX["hiphop_fx.c: 32 KB Vinyl Brake/DJFX/Wow + 16 KB Tape Echo + SP-303 Comp + 12-bit Grit + Crackle + Isolator"]
    end

    subgraph HAL["src/hal/ (Shared across all flavors)"]
        AUDIO["I2S0 EasyDMA 48 kHz (CS42L42 + TAS2505)"]
        CTRL["SAADC Faders + AIN0/1 Ladders + Fn GPIO"]
        LEDS["PWM2 Track LEDs + PWM3 Play LEDs"]
        MIDI["USB-C MIDI UMP (Clock + Notes + CC)"]
    end

    CLK --> SEQ
    EUC --> SEQ
    SEQ -->|"sample-accurate triggers + chord slots"| DSP
    KICK -.->|"side-chain pump env"| FX
    KICK --> FX
    SNARE --> FX
    HAT --> FX
    CHORD --> FX
    FX --> AUDIO
    CTRL --> UI --> SEQ
    UI --> DSP
    UI --> LEDS
    MIDI <--> CLK
```

---

## 3. 4-Voice Lo-Fi Synthesis Engine (`src/dsp/hiphop_voices.{h,c}`)

All voices reuse inline primitives from [`src/dsp/drum_voices.h`](../src/dsp/drum_voices.h): `k_sine_lut_256`, `k_wavefold_lut_256`, `sp1_soft_clip()`, `sp1_xorshift32_noise()`, and `sp1_svf_t`.

### Track 1 — Dusty Kick / 808 Boom (`sp1_hh_kick_t`)
- **Topology:** Sine/triangle body with exponential pitch drop + transient knock/grit burst + soft-clip saturation + warm 1-pole LPF. `p0` (`Kick ↔ 808`) morphs seamlessly from tight MPC/SP-1200 punchy kick (`0.0`) to deep sustained 808 sub boom (`1.0`).
- **Side-Chain Output:** Produces `kick_duck_env` (`[0.0f..1.0f]`, fast attack, tempo-scaled release) driving both optional chord ducking and the SP-303 Vinyl Sim bus pump.
- **4 Voice Params:** `p0` Kick↔808 Morph · `p1` Tune (`34–78 Hz`) · `p2` Punch / Knock · `p3` Grit / Saturation.

### Track 2 — Boom-Bap Snare / Clap / Rim (`sp1_hh_snare_t`)
- **Topology:** Tuned drum shell sine body + band-passed `xorshift32` snare wire burst + woody rimshot ping. Velocity (`0.25..1.0`) scales snare wire brightness and body punch so Dilla ghost notes whisper softly while backbeats crack.
- **4 Voice Params:** `p0` Tone / Shell Pitch · `p1` Decay · `p2` Snap / Wire Crisp · `p3` Morph (`Boom-Bap Snare ↔ Clap/Crunch ↔ Woody Rim`).

### Track 3 — Swung Hat / Shaker (`sp1_hh_hat_t`)
- **Topology:** 4 inharmonic metallic square/triangle oscillators + band-passed noise air passed through a resonant HP/BP Cytomic SVF. Naturally chokes prior decay on retrigger for tight MPC open/closed interplay.
- **4 Voice Params:** `p0` Pitch / Metallic Tune · `p1` Decay (Tight Closed ↔ Loose Open) · `p2` Morph (`Dusty Hat ↔ Lo-Fi Shaker`) · `p3` Tone / Air Filter.

### Track 4 — Dusty Lo-Fi Chords (`sp1_hh_chord_t`)
- **Topology:** 4-note paraphonic voice (4 × `uint32_t` phase accumulators with subtle per-note strum stagger & analog pitch detune) + optional **Root Bass Layer** (`-1` octave warm sine/triangle bass oscillator) → shared **stereo Cytomic TPT SVF** + warm saturation + slow tremolo/warmth.
- **4 Timbre Engines (`SP1_HH_ENGINE_*`):**
  1. `Rhodes EP` — bell tine overtone + warm sine fundamental + gentle stereo tremolo
  2. `Wurlitzer Bite` — asymmetric soft-clipped reed warmth + percussive bark
  3. `Tape Brass` — detuned filtered sawtooth pad with slow swell attack
  4. `Lo-Fi Organ` — hollow 16'/8'/4' drawbar additive stack through tape grit
- **4 Voice Params:** `p0` Filter Cutoff · `p1` Decay / Strum · `p2` Root Bass Layer Level · `p3` Engine / Warmth.

---

## 4. 48 KB SP-303/404 Master FX Bus (`src/dsp/hiphop_fx.{h,c}`)

| Sub-Block | Static SRAM | Clock / Geometry | Function |
|---|---:|---|---|
| **Stereo Vinyl / Tape Buffer** | **`32,768 B` (`32.0 KB`)** | `8,192` stereo `int16_t` frames @ `24 kHz` (`2×` decimation, `341 ms` real-time) | Momentary **Vinyl Brake / Tape-Stop** (`1.0× → 0.0×` deceleration + clickless spin-up), **SP-404 DJFX Looper** (`1/8–1/32` pitch-droppable repeat), **Cassette Wow & Flutter** |
| **Warm Lo-Fi Tape Echo** | **`16,384 B` (`16.0 KB`)** | `2 × 4,096` mono `int16_t` @ `8 kHz` (`6×` decimation, `512 ms`/tap) | Tempo-synced stereo ping-pong / slapback tape echo with 1-pole darkening, soft clip, and momentary **Echo Throw** |
| **SP-303 Vinyl Sim Comp** | `0 B` (registers) | `48 kHz` per-sample | Bus + kick side-chain envelope pump + warm makeup glue |
| **12-Bit / SP-1200 Grit** | `0 B` (registers) | `48 kHz` per-sample | Continuous zero-order-hold sample-rate reduction (`48 kHz → 6 kHz`) + bit quantization (`16-bit → 6-bit`) |
| **Vinyl Crackle & Tape Hiss** | `0 B` (registers) | `48 kHz` per-sample | Sparse `xorshift32` dust ticks + filtered pink-ish cassette hiss |
| **Warm DJ Isolator** | `0 B` (registers) | `48 kHz` stereo TPT SVF | `LP ↔ Flat (0.45..0.55 bypass deadzone) ↔ HP` performance filter + soft clipper |
| **Total FX SRAM** | **`~48.5 KB`** | — | **Matches `takt-drum` (`48.2 KB`) and `takt-dub` (`48.4 KB`)** |

### Vinyl Brake & DJFX Looper Details
- **Vinyl Brake (`Fn + T1`):** On engage, smoothly ramps read-head playback speed from `1.0f` down to `0.0f` over `200–700 ms` (set by `brake_speed`), reading backwards in age from the `24 kHz` stereo ring buffer with linear interpolation so pitch drops authentically like stopping a Technics 1200 platter by hand. Once speed reaches `< 0.01f`, audio gently fades to quiet vinyl crackle/silence (zero clicks or DC pops). On release, ramps playback back to live `1.0f` with a short 64-frame crossfade so the beat snaps right back into pocket!
- **DJFX Looper (`Fn + T2`):** Captures a tempo-synced stereo slice (`1/8`, `1/16`, `1/32`) in the same `24 kHz` stereo ring buffer with 64-frame boundary crossfading, plus adjustable playback pitch (`0.5×` to `1.0×`) via `Fn + F1` for gritty SP-404 DJFX pitch-drop stutters.
- **Cassette Wow & Flutter:** When neither Brake nor DJFX is active, a dual-rate LFO (`0.6 Hz` wow + `5.2 Hz` subtle flutter) modulates a short read offset (`1–8 ms`) inside the `24 kHz` stereo buffer for genuine analog tape pitch warble with zero extra SRAM!

---

## 5. Sequencer, 4-Bar Jazz Progressions & Dilla Pocket (`src/core/hiphop_seq.{h,c}`)

### 6 Curated 4-Bar Jazz / Lo-Fi Progressions (`SP1_HH_PROG_*`)
Each progression defines 4 chord slots (1 bar each, steps `0..15`, `16..31`, `32..47`, `48..63` across a 64-step 4-bar phrase), each with root semitone offset + 4-note jazz voicing:
1. **`Dilla ii–V–I–vi`** — `Dm9 → G13 → Cmaj9 → Am9` (warm neo-soul / Donuts classic)
2. **`90s Boom-Bap`** — `Cm9 → Abmaj7 → Fm9 → G7alt` (East Coast moody minor)
3. **`Midnight Lo-Fi`** — `Fm9 → Cm9 → Abmaj7 → Gsus4` (rainy late-night Rhodes)
4. **`Golden Era`** — `Cm7 → Bbmaj7 → Abmaj7 → Bb6` (Nujabes / Jazzy Jeff bounce)
5. **`Soulful Rhodes`** — `Cmaj9 → Am9 → Dm9 → G9` (uplifting Sunday morning loop)
6. **`Dusty 808 Soul`** — `Cm9 → Fm9 → Gm7 → Cm9` (hypnotic dark minor pocket)

### 4 Curated Hip-Hop Kits (`SP1_HH_KIT_*`)
1. **`90s Boom-Bap`** (`90 BPM`, `C`, *90s Boom-Bap*, `58%` MPC swing, punchy kick + crisp crack snare + `+12 ms` lazy hat)
2. **`Dilla Donuts`** (`86 BPM`, `F`, *Dilla ii–V–I–vi*, `64%` drunk swing, dusty kick + `+18 ms` late snare + ghost hits + Rhodes + heavy Vinyl Sim pump)
3. **`Midnight Lo-Fi`** (`78 BPM`, `Eb`, *Midnight Lo-Fi*, `56%` swing, warm muted kick + woody rim + lo-fi shaker + lush Tape Echo & Crackle)
4. **`Dusty 808 Soul`** (`94 BPM`, `G`, *Dusty 808 Soul*, `60%` swing, sustained 808 boom + tight clap-snare + Wurlitzer chops + 12-bit grit)

### Pattern Morphing (Template + Euclidean Density)
- Each kit boots with a musical 16-step boom-bap groove template (including accented downbeats and soft ghost notes on snare/hats).
- Adjusting **Track Density** in Mode 3 smoothly thins or thickens the groove via Bjorklund Euclidean masks + ghost-note density so every fader position stays deeply musical without losing the hip-hop pocket.

---

## 6. SP-1 Hardware-Safe Control Map & Dual 4-LED HUD (`src/core/hiphop_ui_mapper.{h,c}`)

Preserves identical base SP-1 muscle memory across all `takt` flavors (`Play`, `Vol±` standalone, short-press `Function` cycles Modes `1→5`, hold `Function` while stopped `>= 3 s` powers off, anti-clobber fader latch `Δ >= 64`).

### 5-Mode Control Matrix

| Mode (Side LED) | Unshifted `F1–F4` | Tap `T1–T4` | `RWD (<<)` / `FWD (>>)` | `Hold T_x + F1..F4` |
|---|---|---|---|---|
| **1. VINYL FX (Home)** *(LED 1)* | `F1`: Vinyl Sim Pump · `F2`: Warm Isolator · `F3`: 12-Bit Grit · `F4`: Tape Echo Wet | Mute Toggle (`Kick / Snare / Hat / Chords`) | Cycle Echo Division (`1/16..dot 1/4`) | `F1`: Wow & Flutter · `F2`: Vinyl Crackle/Hiss · `F3`: Echo Feedback · `F4`: Brake Speed |
| **2. CHORDS & CHOP** *(LED 2)* | `F1`: Chord Cutoff · `F2`: Decay / Strum · `F3`: Key / Root (`C..B`) · `F4`: Progression (`1..6`) | **MPC Chop Pads:** Live trigger **Chords 1–4** of active progression! | Transpose Key (`±1` semitone) | `F1`: Engine (`Rhodes/Wurli/Brass/Organ`) · `F2`: Root Bass Layer · `F3`: Chord Rhythm (`CHOP/SOUL/SPARSE/PAD`) · `F4`: Stereo Spread |
| **3. GROOVE / DILLA** *(LED 3)* | `F1–F4`: Track 1–4 Groove / Euclidean Density | Mute Toggle | Global MPC Swing (`50–70%`) | `F1`: Dilla Micro-Timing (`±35 ms`) · `F2`: Ghost / Probability · `F3`: Rotation · `F4`: Length (`1..32`) |
| **4. MIXER** *(LED 4)* | `F1–F4`: Track 1–4 Mix Level | Mute Toggle | Master Tempo (`±2` tap / `±5` hold, `60–140 BPM`) | `F1`: Track Tone (`LP↔HP`) · `F2`: Stereo Pan · `F3`: Echo Send · `F4`: Side-Chain Pump |
| **5. KIT & VOICE** *(LEDs 1+4)* | `F1`: Kick↔808 · `F2`: Snare Morph · `F3`: Hat↔Shaker · `F4`: Chord Warmth | Live Pad Audition (`T1–T4`) | Cycle **4 Hip-Hop Kits** | Deep 4-Param Voice Edit (`p0..p3` for held track) |

### SP-404 Live MFX Overlay (`Hold Function` while Playing `>= 200 ms`)
- **`Fn + T1`**: Momentary **Vinyl Brake / Tape-Stop**
- **`Fn + T2`**: Momentary **SP-404 DJFX Looper** (`1/16` gritty beat repeat)
- **`Fn + T3`**: Momentary **Drum Drop** (mutes `T1–T3`, chords + echo solo)
- **`Fn + T4`**: Momentary **Tape Echo Throw** (sends snare + chords into high-feedback echo)
- **`Fn + F1`**: Live **Brake Time / DJFX Pitch** (`0.5×..1.0×`)
- **`Fn + F2`**: Live **Warm Isolator Sweep**
- **`Fn + F3`**: Live **12-Bit Grit Swell**
- **`Fn + F4`**: Live **Vinyl Sim Pump & Crackle Swell**
- **`Fn + RWD / FWD`**: Momentary **`±6%` Turntable Nudge**

### Dual 4-LED Visual Language
- **4 Track LEDs (`PWM2`):**
  - *Priority 1:* Temporary parameter meter (`600–900 ms`) on fader/button edit.
  - *Priority 2:* Active **SP-404 Live MFX** animation (Vinyl Brake = collapsing turntable spin-down sweep; DJFX = rapid ratchet strobe; Drum Drop = `T4` chord beacon; Echo Throw = pulsing ripple).
  - *Priority 3 (Mode 2 CHORDS):* Lights up the active chord slot (`1–4`) in the 4-bar progression as a visual chord-chop indicator!
  - *Priority 4 (Mode 1 VINYL FX & others):* Live trigger flashes + kick Vinyl Sim pump glow (`255` accent / `180` normal / `90` ghost / `28` idle / `6` muted).
- **4 Side LEDs (`PWM3`):** Same proven priority stack as `takt-drum` & `takt-dub`: Volume HUD → Mode Toast → Quarter-Note Beat Chaser → Battery Bar → Dim Active-Mode Glow.

---

## 7. Static SRAM & Cortex-M4F Cycle Budget

| Component | `takt-drum` | `takt-dub` | `takt-hiphop` (Target) | Notes |
|---|---:|---:|---:|---|
| Zephyr + BSP + `src/hal/` | `~62.4 KB` | `~62.4 KB` | `~62.4 KB` | Shared unchanged |
| `src/core/` (Seq + UI + Clock) | `1.2 KB` | `1.2 KB` | `~1.6 KB` | Adds 4-bar chord progression + ghost masks |
| `src/dsp/` Voices | `0.65 KB` | `0.7 KB` | `~0.9 KB` | Kick/808 + Snare + Hat + 4-note Chords + Root Bass |
| `src/dsp/` Master FX Buffers | `48.2 KB` | `48.4 KB` | **`~48.6 KB`** | `32 KB` `24 kHz` Vinyl/DJFX + `16 KB` `8 kHz` Tape Echo |
| Engine Block Buffers | `2.7 KB` | `2.7 KB` | `2.7 KB` | `7 × 96 × float` |
| **Total Static SRAM** | **`~114 KB`** | **`~115 KB`** | **`~116 KB`** | **~12 KB below `128 KB` CI gate; >139 KB free** |
| **Worst-Case Audio CPU (96 frames)** | `50.7%` | `~44–50%` | **`~45–52%` est.** | Shared stereo chord SVF; `24 kHz` vinyl buf + `8 kHz` echo |

---

## 8. Multi-Flavor Scaling Architecture (`flavors.json`)

To make adding the 3rd, 4th, and future `takt` flavors effortless and error-proof, `takt` introduces a single root **`flavors.json`** manifest describing each flavor (`id`, `binary_name`, `usb_product_name`, `core_sources`, `dsp_sources`, `kconfig_overlay`):

- **`CMakeLists.txt`**: Reads `flavors.json` via native CMake `string(JSON ...)` (zero extra build dependencies) to validate `-DSP1_APP=<id>`, select `CORE_SOURCES` / `DSP_SOURCES`, layer `prj_<id>.conf`, and set `TAKT_USB_PRODUCT_NAME`.
- **`.github/workflows/ci.yml`**: Dynamically discovers `matrix.app` from `flavors.json` so every new flavor automatically receives hardened ARM builds, zero-warning checks, anti-brick vector/flash verification, and the `<= 128 KB` SRAM gate.
- **`.github/workflows/release.yml`**: Dynamically downloads all `takt-*-firmware` artifacts, verifies every `.sha256`, and publishes all `.bin` + `.sha256` files together on tagged releases.
- **`site/data/`**: Registers `site/data/flavor-hiphop.js` in `site/data/flavors.js` so the interactive web manual & flasher scales cleanly to 3+ flavors.
