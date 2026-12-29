# `takt-hiphop` — User Manual (SP-303/404 Lo-Fi Beatbox for the SP-1)

Welcome to **`takt-hiphop`**, a standalone 48 kHz lo-fi hip-hop beatbox and jazz-chord chop machine for the **Teenage Engineering Stem Player (SP-1)**.

---

## Quick Start (First 60 Seconds)

1. **Press `Play`** to start **Kit 1: 90s Boom-Bap** (`90 BPM`, `58%` MPC swing, `Cm9 → Abmaj7 → Fm9 → G9` Rhodes chops).
2. **Ride `F1–F4`** in **Mode 1 (`VINYL FX` Home):**
   - `F1`: **SP-303 Vinyl Sim Pump** (kick side-chain glue)
   - `F2`: **Warm DJ Isolator** (`LP` left ↔ `Flat` center ↔ `HP` right)
   - `F3`: **12-Bit / SP-1200 Grit**
   - `F4`: **Warm Tape Echo Wet**
3. **Fire SP-404 Live MFX:** Hold **`Function (••)`** while playing and press:
   - **`Fn + T1`**: **Vinyl Brake / Tape-Stop** (spins down to crackling vinyl halt; release to snap right back in!)
   - **`Fn + T2`**: **SP-404 DJFX Looper** (`1/16` gritty beat repeat; slide `Fn + F1` to drop pitch!)
   - **`Fn + T3`**: **Drum Drop** (mutes Kick/Snare/Hat so Chords + Echo float solo!)
   - **`Fn + T4`**: **Tape Echo Throw** (floods Snare & Chords into saturated ping-pong echo!)
4. **Chop Chords Live:** Short-press **`Function (••)`** once to enter **Mode 2 (`CHORDS & CHOP`)**, then tap **`T1–T4`** like MPC sample chop pads to trigger Chords 1, 2, 3, and 4 of the active 4-bar jazz progression!

---

## Global Controls (Identical Across All `takt` Flavors)

- **`Play`**: Start / Stop transport (standalone, never used in chords).
- **`Vol-` / `Vol+`**: Master Volume (`±8`, `0..127`, `800 ms` vertical Side LED bar).
- **Short-Press `Function (••)` (`< 200 ms`)**: Cycles **Modes `1 → 2 → 3 → 4 → 5 → 1`** with a `1.68 s` Side LED Mode Toast.
- **Hold `Function (••)` While Playing (`>= 200 ms`)**: Activates the **SP-404 Live MFX Overlay**.
- **Hold `Function (••)` While Stopped (`>= 3.0 s`)**: Graceful `SYSTEM_OFF`.
- **Anti-Clobber Fader Pickup**: Changing modes or holding a pad latches all 4 faders until moved `>= 64 LSB` (~1.6%), so parked faders never jump parameters.

---

## 5-Mode Control Reference

| Mode (Side LED) | Unshifted `F1–F4` | Tap `T1–T4` | `RWD (<<)` / `FWD (>>)` | `Hold T_x + F1..F4` |
|---|---|---|---|---|
| **1. VINYL FX** *(LED 1)* | `F1` Vinyl Sim Pump · `F2` Warm Isolator · `F3` 12-Bit Grit · `F4` Tape Echo Wet | Mute Toggle (`T1–T4`) | Cycle Echo Div (`1/16..1/4`) | `F1` Wow & Flutter · `F2` Crackle/Hiss · `F3` Echo Feedback · `F4` Brake Speed |
| **2. CHORDS & CHOP** *(LED 2)* | `F1` Cutoff · `F2` Decay/Strum · `F3` Key (`C..B`) · `F4` Progression (`1..6`) | **MPC Chop Pads:** Fire **Chords 1–4** live! | Transpose Key (`±1` st) | `F1` Engine (`Rhodes/Wurli/Brass/Organ`) · `F2` Root Bass Layer · `F3` Chord Rhythm · `F4` Stereo Spread |
| **3. GROOVE / DILLA** *(LED 3)* | `F1–F4` Track 1–4 Groove / Euclidean Density | Mute Toggle (`T1–T4`) | Global MPC Swing (`50–70%`) | `F1` Dilla Drag (`±35 ms`) · `F2` Ghost Prob · `F3` Rotation · `F4` Length (`1..32`) |
| **4. MIXER** *(LED 4)* | `F1–F4` Track 1–4 Mix Level | Mute Toggle (`T1–T4`) | Tempo (`±2` tap / `±5` hold, `60–140 BPM`) | `F1` Tone (`LP↔HP`) · `F2` Pan · `F3` Echo Send · `F4` Side-Chain Pump |
| **5. KIT & VOICE** *(LEDs 1+4)* | `F1` Kick↔808 · `F2` Snare↔Clap↔Rim · `F3` Hat↔Shaker · `F4` Chord Warmth | Live Pad Audition | Cycle **4 Hip-Hop Kits** | Deep 4-Param Voice Edit (`p0..p3` for held track) |

---

## 4 Curated Hip-Hop Kits (Mode 5 · `RWD / FWD`)

1. **90s Boom-Bap** (`90 BPM`, `C`, `58%` swing): Punchy MPC kick, crisp crack snare, `+12 ms` lazy hat, Rhodes `CHOP` on *90s Boom-Bap* (`Cm9 → Abmaj7 → Fm9 → G9`).
2. **Dilla Donuts** (`86 BPM`, `F`, `64%` drunk swing): Dusty round kick, `+18 ms` late snare with whisper ghost hits, warm Rhodes on *Dilla ii–V–I–vi* (`Dm9 → G9 → Cmaj9 → Am9`), heavy Vinyl Sim pump.
3. **Midnight Lo-Fi** (`78 BPM`, `Eb`, `56%` swing): Muted warm kick, woody rimshot, soft filtered shaker, Tape Brass `PAD` on *Midnight Lo-Fi* (`Fm9 → Cm9 → Abmaj7 → Gsus4`), deep echo & vinyl dust.
4. **Dusty 808 Soul** (`94 BPM`, `G`, `60%` bounce): Deep sustained 808 sub boom, layered clap-crunch snare, crisp hat, Wurlitzer bite on *Dusty 808 Soul* (`Cm9 → Fm9 → Gm7 → Cm9`) + 12-bit crunch.

---

## 4×4 Deep Voice Edit Matrix (Mode 5 · `Hold T_x + F1..F4`)

| Track | Voice | `F1 (p0)` | `F2 (p1)` | `F3 (p2)` | `F4 (p3)` |
|---|---|---|---|---|---|
| `T1` | **Kick / 808** | Kick ↔ 808 Morph | Tune (`34–76 Hz`) | Punch / Knock | Grit / Drive |
| `T2` | **Snare / Rim** | Shell Pitch | Decay | Wire Snap Crisp | Snare ↔ Clap ↔ Rim |
| `T3` | **Hat / Shaker** | Metallic Tune | Decay (Choked) | Hat ↔ Shaker Morph | Air Filter Cutoff |
| `T4` | **Lo-Fi Chords** | Filter Cutoff | Decay / Strum | Root Bass Layer | Warmth / Drive |

---

## USB-C MIDI (`Takt Hip-Hop`)

- **Clock:** 24 PPQN Master & automatic USB-C MIDI Clock follower (`500 ms` seamless failover).
- **MIDI IN (Any Ch):** Incoming Note On re-roots the active progression and immediately plays a Dusty Lo-Fi Chord stab.
- **MIDI OUT:** Channel 1 = GM Drums (`36` Kick/808, `38` Snare/Rim, `42` Hat/Shaker with ghost-note velocities); Channel 2 = Lo-Fi Chord root notes.
