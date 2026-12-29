# `takt-dub` — Dub Techno Firmware User Manual (SP-1)

`takt-dub` is a dedicated dub techno firmware variant for the **Teenage Engineering Stem Player (SP-1)** built on the same verified nRF52840 HAL and zero-heap C11 audio engine as `takt-drum`.

Where `takt-drum` is a Euclidean drum machine + 303 acid bass synth, **`takt-dub`** centers on **deep dub chord stabs**, a **root-locked side-chained sub bass**, and a **4-line cross-routable `6 kHz` tape delay matrix (`A–D`)** with live **Dub Moves** under one hand.

---

## 1. Flashing `takt-dub.bin`

Both `takt-drum.bin` and `takt-dub.bin` are linked into `slot0_partition` at `0x00020000` (`CONFIG_USE_DT_CODE_PARTITION=y`) and never touch the Teenage Engineering recovery bootloader (`0x00000`–`0x1FFFF`).

1. Power off the SP-1 (hold **Function `••`** for **3 seconds** while stopped).
2. Hold **Track 1 (`T1`) + Track 4 (`T4`)** simultaneously.
3. While holding `T1+T4`, connect USB-C to your computer. All 4 Track LEDs glow solid.
4. Open [solderless.engineering](https://solderless.engineering) in Chrome/Edge, select **`takt-dub.bin`** (verify against `takt-dub.bin.sha256`), flash, and unplug.

---

## 2. Global Hardware Controls

| Control | Action |
|---|---|
| **`Play`** | Standalone **Start / Stop** (never used in chords). |
| **`Vol-` / `Vol+`** | 100% standalone **Master Volume** (`±8`, `800 ms` vertical Side LED HUD). |
| **Short-press `Function (••)` (`< 200 ms`)** | Cycles **Modes 1 → 2 → 3 → 4 → 5 → 1** with Side LED Mode Toast (`1.2 s` solid + `2×` blink). |
| **Hold `Function (••)` while Playing** | Activates the **Live Dub Moves Overlay** (suppresses power-off while playing). |
| **Hold `Function (••)` for `3.0 s` while Stopped** | Graceful `SYSTEM_OFF` (battery) or USB soft-off standby (hold `1.5 s` to wake). |

> **Anti-clobber faders:** Switching modes or holding a Track/Function modifier latches all four faders. Move a fader by at least ~1.6% (`64` raw LSB) to engage it cleanly without parameter jumps.

---

## 3. The 5 Performance Modes

| Mode (Side LED) | Unshifted `F1–F4` | Tap `T1–T4` | `RWD (<<)` / `FWD (>>)` | `Hold T_x + F1..F4` |
|---|---|---|---|---|
| **1. DUB (Home)** *(LED 1)* | `F1` Feedback · `F2` Echo Cutoff · `F3` Drive/Res · `F4` Wet Return | Mute Toggle (`Kick / Chord / Sub / Perc`) | Cycle Delay **Route** (`Chain`, `Parallel`, `Ping-Pong`, `Matrix`, `Isolated`) | `F1` Base Time · `F2` Ratio Spread · `F3` Surface (Crackle/Hiss) · `F4` Tape Wow |
| **2. CHORD & SUB** *(LED 2)* | `F1` Chord Cutoff · `F2` Stab Decay · `F3` Root (`C..B`) · `F4` Voicing (`m7..m11`) | `T1` Stab Audition · `T2` Mutate Sub · `T3` Regen Sub · `T4` Invert/Spread | Transpose Root (`±1` semitone) | `F1` Chord Engine (`VA/FM/Org/Fold`) · `F2` Res/Env Mod · `F3` Sub Oct (`T3`) / Chord Groove (`T1/T2/T4`) · `F4` Sub Density/Slide |
| **3. GROOVE** *(LED 3)* | `F1–F4` Track 1–4 Euclidean Hits (`0..n`) | Mute Toggle | Global Swing (`50–66%`) | `F1` Speed (`0.25×..2×`) · `F2` Rotation · `F3` Dilla Offset (`±35 ms`) · `F4` Length (`1..32`) |
| **4. MIXER** *(LED 4)* | `F1–F4` Track 1–4 Mix Level | Mute Toggle | Master Tempo (`±2 BPM` tap / `±5 BPM` hold) | `F1` Tone (`LP↔Flat↔HP`) · `F2` Stereo Pan · `F3` Delay Send · `F4` Hit Probability |
| **5. VOICE EDIT** *(LEDs 1+4)* | `F1` Kick Punch · `F2` Chord Engine · `F3` Sub Tone · `F4` Perc Morph | Live Pad Audition (`T1–T4`) | Cycle **4 Dub Kits** | Deep 4-Param Voice Edit (`p0..p3` for held track) |

---

## 4. Live Dub Moves Overlay (`Hold Function` while Playing)

Hold **`Function (••)`** during playback to turn the SP-1 into a tactile dub console:

- **`Fn + T1` — THROW:** Momentary `100%` Chord + Perc delay send boost and `+0.18` feedback swell; smoothly returns on release.
- **`Fn + T2` — HOLD / FREEZE:** Tap to freeze/unfreeze **Line A** infinitely while new stabs play over lines B–D; hold `>= 400 ms` to freeze **all 4 lines**.
- **`Fn + T3` — REVERSE:** Toggles clickless backwards tape playback across the delay lines.
- **`Fn + T4` — PURGE:** Smooth `~40 ms` clickless fade-out and buffer wipe across all 4 lines.
- **`Fn + F1` — Hold Loop Speed:** `0.5×` (-1 oct) · `1×` · `1.5×` (+5th) · `2×` (+1 oct).
- **`Fn + F2` — Echo Cutoff Ride:** Immediate dark-to-bright filter sweep across all 4 delay lines.
- **`Fn + F3` — Tape Time Glide:** Continuous Doppler pitch-bend across delay lines (locks to nearest tempo division `120 ms` after release).
- **`Fn + F4` — Global Surface:** Swell vinyl crackle and tape hiss.
- **`Fn + RWD / FWD`:** Momentary **`±6%` DJ Tape Tempo Bend**.

---

## 5. 4-Line Tape Delay Matrix (`A–D`)

Each of the 4 mono delay lines holds `6,144 × int16_t` samples clocked at **`6 kHz`** (`8×` warm tape decimation), yielding up to **`~1,024 ms` per line** (`4.10 s` chained) inside `48.0 KB` static SRAM.

### 5 Routing Topologies (Mode 1 `RWD / FWD`)
1. **Chain:** `A → B → C → D → A` (long evolving dub spiral)
2. **Stereo Parallel:** `A/C` left, `B/D` right, gentle cross-feedback
3. **Ping-Pong Pairs:** `A ↔ B` (tight rhythm) + `C ↔ D` (cavern wash)
4. **Matrix / Star:** Each line feeds its next neighbor (`0.7`) + opposite line (`0.3`)
5. **Isolated:** 4 independent stereo-panned delay taps (zero cross-bleed)

### 4 Ratio Spreads (Mode 1 `Hold T_x + F2`)
1. **Dub Classic:** `1×, 1.5×, 2×, 3×`
2. **Golden:** `1×, 1.25×, 1.62×, 2×`
3. **Tight:** `1×, 1×, 1.5×, 2×`
4. **Half-Time:** `1×, 2×, 3×, 4×`

---

## 6. Built-In Dub Kits (Mode 5 `RWD / FWD`)

1. **Warm Berlin** — `118 BPM`, `C min7`, deep 4/4 kick, `SKANK` offbeat VA Saw stabs, rolling sub, woody rimshot, **Chain** delay.
2. **Underwater** — `112 BPM`, `F min9`, muted thump kick, `SPARSE` Organ/Sine stabs, deep pedal sub, airy shaker, **Matrix** cavern delay.
3. **Tape Dubplate** — `122 BPM`, `A sus4`, punchy kick, `ONE` Wavefold chord throw, fifths sub, crisp dub hat, **Ping-Pong Pairs** + heavy Surface.
4. **Industrial** — `126 BPM`, `D quartal`, driven kick, Euclidean `E(5,16,3)` 2-Op FM Glass pulse, dark octave sub, **Stereo Parallel**.

---

## 7. Dual 4-LED Visual Language ("The Screenless Record")

- **4 Track LEDs (`PWM2`):**
  1. Temporary parameter meter (`600–900 ms`) when moving faders or rockers.
  2. Active Dub Move animations (**Purge** fast collapse, **Throw** white-hot flash, **Reverse** backward chase, **Hold** breathing glow on frozen lines).
  3. **Mode 1 (`DUB` Home):** Live **Echo Energy Meters** across Delay Lines **`A, B, C, D`**, glowing bright on stabs and fading like wearing grooves.
  4. **Modes 2–5:** Per-track trigger flashes (`255` accent / `200` normal / `32` idle / `8` muted).
- **4 Side LEDs (`PWM3`):**
  `800 ms` Volume HUD → `1.68 s` Mode Toast → Quarter-Note Beat Chaser (playing) → `3.0 s` Battery Bar (stopped) → Dim Active-Mode Glow.

---

## 8. USB-C MIDI & Offline Simulator

- **MIDI IN:** 24 PPQN Clock/Start/Stop auto-follower + live Note On triggers the Dub Chord Stab at the incoming root (automatically locking the Sub Bass root).
- **MIDI OUT:** 24 PPQN Clock/Start/Stop + Ch 1 (Kick/Perc), Ch 2 (Chord root), Ch 3 (Sub Bass).
- **Offline 48 kHz WAV Showcase:**
  ```bash
  cmake -S tests -B build-host && cmake --build build-host -j
  ./build-host/sp1_dub_sim --wav /tmp/sp1_dub_showcase.wav --kit 0 --duration-ms 8000
  ```
