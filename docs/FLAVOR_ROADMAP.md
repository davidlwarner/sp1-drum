# `takt` Firmware Flavor Roadmap

`takt` is a single-monorepo multi-flavor platform for the **Teenage Engineering Stem Player (SP-1)** (Nordic nRF52840 @ 64 MHz ARM Cortex-M4F, `256 KB` SRAM with `<= 128 KB` CI gate, `892 KB` `slot0_partition` Flash, `48 kHz` / 96-frame `2.0 ms` audio blocks). All flavors share the verified hardware BSP, HAL, USB-C MIDI 24 PPQN clock, Bjorklund Euclidean core, and base SP-1 muscle memory, and are wired declaratively through [`flavors.json`](../flavors.json).

---

## Shipped Flavors

| Flavor | Binary / USB Name | Musical Identity | Spec & Manual |
|---|---|---|---|
| **`takt-drum`** | `takt-drum.bin` (`Takt Drum`) | 4-track Euclidean drum machine + 303 acid bass + live Dub Siren + tape ping-pong delay & stutter | [`USER_MANUAL.md`](USER_MANUAL.md) |
| **`takt-dub`** | `takt-dub.bin` (`Takt Dub`) | Deep dub techno — 4-note chord stabs + root-locked side-chained sub + 4-line `6 kHz` tape delay matrix + Live Dub Moves | [`DUB_SPEC.md`](DUB_SPEC.md) · [`DUB_USER_MANUAL.md`](DUB_USER_MANUAL.md) |
| **`takt-hiphop`** | `takt-hiphop.bin` (`Takt Hip-Hop`) | SP-303/404 lo-fi beatbox — Dilla pocket & MPC swing, 4-bar jazz chords + MPC chop pads, Vinyl Brake, DJFX Looper & Vinyl Sim pump | [`HIPHOP_SPEC.md`](HIPHOP_SPEC.md) · [`HIPHOP_USER_MANUAL.md`](HIPHOP_USER_MANUAL.md) |

---

## Candidate Future Flavors

Each candidate below is scoped to fit inside the shared **`~48 KB` static FX SRAM** and **`<= 55%` (`70,400` cyc/block) Cortex-M4F** real-time envelope. Before implementing any flavor, lock its exact control matrix and DSP architecture in `docs/<FLAVOR>_SPEC.md`.

---

### 1. `takt-techno` (`-DSP1_APP=techno`, `Takt Techno`)
> **Warehouse 4-on-the-floor techno box** — hypnotic Berlin/Detroit driving rhythm, dedicated side-chained **Techno Rumble** bus, industrial FM percussion, and hands-on tension builds.

- **Proposed 4-Track Lineup:**
  - `T1` **Warehouse Kick**: Hard 909-inspired punch with saturating drive + pitch-envelope snap, feeding the dedicated Techno Rumble send and side-chain ducking follower.
  - `T2` **Industrial FM Perc / Clap**: 2-op metallic/clangorous FM percussion morphing from distorted 909 clap to modular warehouse ping.
  - `T3` **Driving Hat / Ride**: Aggressive offbeat open/closed metallic hat + distorted 909 ride with accent choke.
  - `T4` **Hypnotic Modular Lead / Chord Stab**: Resonant acid/FM/ravestab voice driven by polymetric Euclidean loops (`n = 5, 7, 11, 13, 16`) for evolving warehouse tension.
- **Proposed `48 KB` FX SRAM Strategy:**
  - **`24 KB` Techno Rumble Bus**: Short low-passed, diffused feedback reverb/delay tank fed directly by `T1` Kick, heavily side-chain ducked by the dry kick transient and soft-clipped for instant Berghain low-end throb.
  - **`24 KB` Industrial Stereo Delay / Stutter**: Tight tempo-synced dark ping-pong delay + short snare-roll buffer.
  - **Zero-SRAM Stages**: Master asymmetric overdrive/waveshaper + high-resonance DJ Isolator (`LP ↔ Flat ↔ HP`).
- **Proposed `Function`-Hold Overlay (Live Tension Deck):**
  - `Fn + T1`: Momentary **Kick Cut** (drops the kick + rumble cleanly before the drop)
  - `Fn + T2`: Momentary **Snare / Clap Roll** (`1/8 → 1/16 → 1/32` build)
  - `Fn + T3`: Momentary **White-Noise Riser** (band-passed upward filter sweep synced to bar)
  - `Fn + T4`: Momentary **Rumble Freeze / Wash**
  - `Fn + F1..F4`: Live Drive, Isolator Sweep, Riser Resonance, and Rumble Depth.
- **Open Design Questions:**
  - Should `T4` be a monophonic modular/rave-stab voice or a 2-op FM industrial drone?
  - Should Rumble be a dedicated Mode 1 fader (`F1`) alongside Drive, Isolator, and Delay?

---

### 2. `takt-jungle` (`-DSP1_APP=jungle`, `Takt Jungle`)
> **165–175 BPM golden-era jungle & breakbeat machine** — rolling ghost-note break patterns, menacing detuned **Reese bass**, sub-drops, and surgical `1/16–1/64` Amen-style stutter ratchets.

- **Proposed 4-Track Lineup:**
  - `T1` **Jungle Kick / 808 Sub-Drop**: Tight punchy break kick paired with pitch-falling sub-drop layer on bar downbeats.
  - `T2` **Amen Snare / Ghost Break**: High-pitched crisp breakbeat snare with aggressive ghost-note rolls, tunable pitch, and snare-buzz body.
  - `T3` **Chopped Break Hats / Ride**: Fast 16th/32nd shuffled shaker/hat/ride engine driving the breakbeat momentum.
  - `T4` **Detuned Reese / Sub Bass**: Dual detuned saw/triangle oscillators through a resonant low-pass SVF with slow phase-beating LFO modulation and portamento glide.
- **Proposed `48 KB` FX SRAM Strategy:**
  - **`36 KB` Amen Break Slicer / Ratchet Looper** (`24 kHz` stereo ring buffer): Ultra-tight `1/8`, `1/16`, `1/32`, `1/64` beat-repeat ratchets + **Reverse Slice** + **Half-Time / Pitch-Drop** chop tricks.
  - **`12 KB` Dark Dub Slap Echo** (`8 kHz` mono/stereo): Classic reggae/jungle snare & horn echo throws.
  - **Zero-SRAM Stages**: Akai S950-style crunchy low-pass / 12-bit grit + resonant DJ filter + punchy bus limiter.
- **Proposed `Function`-Hold Overlay (Live Break Chop Deck):**
  - `Fn + T1`: **1/16 Ratchet** · `Fn + T2`: **1/32 Roll** · `Fn + T3`: **1/64 Buzz** · `Fn + T4`: **Reverse Break Slice + Echo Throw**
  - `Fn + F1`: **Slice Pitch / S950 Crunch** · `Fn + F2`: **Reese Filter Ride** · `Fn + F3`: **Sub-Drop Trigger / Depth** · `Fn + F4`: **Break Filter Sweep**.
- **Open Design Questions:**
  - Should the sequencer include curated **classic breakbeat step templates** (*Amen*, *Think*, *Apache*, *Hot Pants*) that morph via faders (similar to `takt-hiphop`'s groove templates)?
  - How should `T4` Reese bass melodies be authored on a screenless UI (curated dark minor basslines + mutate/regen like `takt-dub`, or manual pad bass notes)?

---

### 3. `takt-ambient` (`-DSP1_APP=ambient`, `Takt Ambient`)
> **4-voice polyrhythmic generative ambient instrument** — evolving polymetric bell, pluck, and bowed textures flowing into a lush stereo tape delay and shimmer/chorus wash.

- **Proposed 4-Track Lineup (4 Independent Generative Synth Voices):**
  - `T1` **Warm Sub Drone / Pad Anchor**: Slow-attack beating sine/triangle drone or pedal bass following a gentle harmonic drift.
  - `T2` **Modal FM Bell / Glass**: 2-op inharmonic/harmonic FM chime voice with long shimmering tails and stereo pan drift.
  - `T3` **Karplus-Strong / Plucked Harp**: Short waveguide or damped triangle/noise pluck voice for organic arpeggiated ripples.
  - `T4` **Granular / Bowed Texture Voice**: Soft-attack filtered saw/wavefold swell or harmonic fifths pad.
- **Proposed `48 KB` FX SRAM Strategy:**
  - **`32 KB` Stereo Lush Tape Delay** (`8 kHz` or `12 kHz` long stereo taps with slow pitch-mod chorus & warm damping).
  - **`16 KB` Diffused Shimmer / Micro-Reverb Tank** (4-tap FDN or allpass diffuser with optional `+12` octave feedback pitch-shift grain/read-head for ambient shimmer!).
- **Proposed `Function`-Hold Overlay (Live Cloud / Freeze Deck):**
  - `Fn + T1`: **Infinite Cloud Freeze** (locks delay/reverb tank into an endless pad)
  - `Fn + T2`: **Reverse Swell**
  - `Fn + T3`: **Shimmer Boost** (momentary `+12` octave bloom)
  - `Fn + T4`: **Harmonic Shift / Mutate** (gently drifts active scale / polymetric notes)
  - `Fn + F1..F4`: Live Freeze Decay, Shimmer Mix, Tape Wow/Drift, and Global Warmth Filter.
- **Open Design Questions:**
  - Should all 4 voices share a selectable musical scale (`Pentatonic`, `Lydian`, `Dorian`, `Hirajoshi`, `Major 9`) with independent polymetric Euclidean lengths (`n = 5, 7, 11, 13`) and clock divisions (`0.125×..1×`)?
  - Can a lightweight `+12` octave dual-head shimmer stay inside the `<= 55%` Cortex-M4F CPU target alongside 4 melodic voices?

---

### 4. `takt-8bit` (`-DSP1_APP=8bit`, `Takt 8-Bit`)
> **4-channel Game Boy / NES chiptune tracker-synth** — authentic 2× Pulse + Triangle Bass + LFSR Noise channels with instant classic chip arpeggiator chords and bit-authentic FX.

- **Proposed 4-Track Lineup (Classic DMG / 2A03 4-Channel Architecture):**
  - `T1` **Pulse Lead (PW 12.5% / 25% / 50% / 75%)**: Alias-crisp pulse oscillator with selectable duty cycle, pitch slide, and classic fast 3-note **chiptune chord arpeggiator** (`50/60 Hz` tick rate!).
  - `T2` **Pulse Harmony / Counter-Melody**: Second duty-switched pulse channel with optional octave/fifth lock to `T1` or independent Euclidean sequence.
  - `T3` **4-Bit Quantized Triangle Bass**: Authentic 16-step staircase NES triangle bassline with optional pitch-kick transient mode.
  - `T4` **LFSR Noise Drums**: Authentic 15-bit / 7-bit metallic LFSR shift-register noise synthesizing crisp 8-bit kicks, snares, hats, and laser zaps.
- **Proposed `48 KB` FX SRAM Strategy:**
  - Chip engines need far less RAM for voices, leaving the full `48 KB` budget for **Chiptune Stereo Echo (8-bit quantized ping-pong delay)** + **Tracker Beat-Repeat / Pitch-Glitch Stutter** + **Game Boy / NES Speaker Filter**.
- **Proposed `Function`-Hold Overlay (Live Chiptune Arpeggio & Glitch Deck):**
  - `Fn + T1..T4`: Momentary **Arpeggiator Chord Triggers** (`Major`, `Minor`, `Sus4`, `Octave/5th` fast `60 Hz` chip arps on `T1`/`T2`!)
  - `Fn + F1`: **Arp Speed (`30..90 Hz` / Tempo-Synced)** · `Fn + F2`: **Duty-Cycle Sweep** · `Fn + F3`: **Chip Glitch / Stutter** · `Fn + F4`: **8-Bit Echo Mix**.
- **Open Design Questions:**
  - Should melodic patterns use curated chiptune riff banks + live mutate/regen (like `takt-drum`'s 303 Acid Mode), or 4-bar chord progressions (like `takt-hiphop`) that drive the arpeggiator automatically?
  - Should `T1–T4` in Mode 2 double as a live 4-note pentatonic/chip performance pad bank?

---

## Adding a New Flavor (Checklist)

Thanks to the declarative [`flavors.json`](../flavors.json) manifest and [`src/core/engine_api.h`](../src/core/engine_api.h) adapter, adding a new flavor follows a clean, repeatable path:

1. **Design Spec:** Create `docs/<FLAVOR>_SPEC.md` locking the 4 tracks, `<= 48 KB` FX SRAM plan, 5-mode SP-1 control matrix, `Function` overlay, and LED language.
2. **Core & DSP Modules (Pure C11, zero heap, `-Wall -Wextra -Werror`):**
   - `src/dsp/<id>_fx.{h,c}` and `src/dsp/<id>_voices.{h,c}`
   - `src/core/<id>_seq.{h,c}`, `src/core/<id>_ui_mapper.{h,c}`, and `src/core/engine_<id>.c`
3. **Register Flavor:**
   - Add `prj_<id>.conf` (`CONFIG_KERNEL_BIN_NAME="takt-<id>"`)
   - Add the flavor entry to [`flavors.json`](../flavors.json) — `CMakeLists.txt`, `.github/workflows/ci.yml`, and `.github/workflows/release.yml` automatically pick it up!
4. **Tests & Offline Simulator:**
   - Add `tests/test_<id>_{fx,voices,seq,ui_mapper,cycle_budget}.c`, `test_engine_<id>`, C++17 header checks, and `sim/sp1_<id>_sim.c` in [`tests/CMakeLists.txt`](../tests/CMakeLists.txt).
   - Verify all host suites pass under GCC, Clang, and GCC ASan+UBSan, and ARM CI passes the `<= 128 KB` SRAM and anti-brick gates.
5. **Docs & Interactive Site:**
   - Add `docs/<FLAVOR>_USER_MANUAL.md`, `site/data/flavor-<id>.js`, register in [`site/data/flavors.js`](../site/data/flavors.js), render 160 kbps MP3 audio previews into `site/assets/audio/`, add `#<id>` anchor in [`site/index.html`](../site/index.html), and update [`site/data/shared.js`](../site/data/shared.js) & [`README.md`](../README.md).
