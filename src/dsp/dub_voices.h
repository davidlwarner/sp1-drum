#ifndef SP1_DSP_DUB_VOICES_H
#define SP1_DSP_DUB_VOICES_H

/**
 * @file dub_voices.h
 * @brief Pure C11 4-Voice Dub Techno Synthesis Engine + Surface Generator
 *        for 48 kHz ARM Cortex-M4F (nRF52840).
 *
 * Voices:
 *  - Track 1 (0): Dub Kick (sine/tri body + pitch drop + click + drive + 1-pole LP +
 *                 per-sample side-chain kick_duck_env follower).
 *  - Track 2 (1): 4-Note Dub Chord Stab (4 phase accumulators, 4 engines: VA Saw,
 *                 2-Op FM Glass, Organ/Sine Stack, Wavefold Warm; 6 voicings;
 *                 inversion/stereo spread; shared stereo Cytomic TPT SVF).
 *  - Track 3 (2): Sub Bass (root-locked LUT sine + triangle overtone + soft clip +
 *                 35 Hz rumble HPF + legato slide + kick side-chain ducking).
 *  - Track 4 (3): Rim / Hat / Shaker Percussion continuous morph (woody dual-ping
 *                 rimshot <-> metallic 4-osc dub hat <-> band-passed shaker burst).
 *  - Surface:     Vinyl crackle impulses + quiet tape hiss floor.
 *
 * Real-Time & Portability Contract:
 *  - Zero Zephyr headers, zero dynamic allocation, C11 / C++17 compatible.
 *  - Reuses k_sine_lut_256, k_wavefold_lut_256, sp1_soft_clip, sp1_xorshift32_noise,
 *    and sp1_svf_t from dsp/drum_voices.h.
 *  - Zero runtime division inside per-sample render loops, explicit 'f' float suffixes.
 */

#include <stdbool.h>
#include <stdint.h>

#include "dsp/drum_voices.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SP1_DUB_NUM_TRACKS          4U
#define SP1_DUB_NUM_KITS            4U
#define SP1_DUB_NUM_VOICE_PARAMS    4U
#define SP1_DUB_CHORD_NOTES         4U
#define SP1_DUB_PERC_HAT_OSCS       4U

typedef enum {
    SP1_DUB_TRACK_KICK  = 0,
    SP1_DUB_TRACK_CHORD = 1,
    SP1_DUB_TRACK_SUB   = 2,
    SP1_DUB_TRACK_PERC  = 3
} sp1_dub_track_t;

typedef enum {
    SP1_DUB_ENGINE_VA_SAW   = 0,    /* Warm detuned sawtooth stack */
    SP1_DUB_ENGINE_FM_GLASS = 1,    /* 2-op FM sine PM metallic dub stab */
    SP1_DUB_ENGINE_ORGAN    = 2,    /* Hollow additive sine stack + soft clip */
    SP1_DUB_ENGINE_WAVEFOLD = 3,    /* Triangle/sine stack through k_wavefold_lut_256 */
    SP1_DUB_ENGINE_COUNT    = 4
} sp1_dub_chord_engine_t;

typedef enum {
    SP1_DUB_VOICING_MIN7    = 0,    /* 0, 3, 7, 10 */
    SP1_DUB_VOICING_MIN9    = 1,    /* 0, 3, 7, 14 */
    SP1_DUB_VOICING_SUS4    = 2,    /* 0, 5, 7, 12 */
    SP1_DUB_VOICING_QUARTAL = 3,    /* 0, 5, 10, 15 */
    SP1_DUB_VOICING_DIM7    = 4,    /* 0, 3, 6, 9 */
    SP1_DUB_VOICING_MIN11   = 5,    /* 0, 3, 10, 17 (4-note spread min11) */
    SP1_DUB_VOICING_COUNT   = 6
} sp1_dub_voicing_t;

/* Track 1 — Dub Kick with side-chain ducking follower. Static RAM: ~88 B. */
typedef struct {
    uint32_t phase;
    float amp_env;
    float pitch_env;
    float click_env;
    float duck_env;
    float duck_target;
    float lp_z;
    float lp_g;
    float amp_decay_coeff;
    float pitch_decay_coeff;
    float click_decay_coeff;
    float duck_release_coeff;
    float base_freq_hz;
    float pitch_span_hz;
    float velocity_gain;
    float tune_param;       /* p0: 36..70 Hz */
    float decay_param;      /* p1: 80..450 ms */
    float punch_param;      /* p2: Punch / LP Cutoff */
    float drive_param;      /* p3: Soft-clip drive */
    bool active;
    uint8_t pad[3];
} sp1_dub_kick_t;

/* Track 2 — 4-Note Dub Chord Stab with shared stereo Cytomic TPT SVF. Static RAM: ~224 B. */
typedef struct {
    uint32_t phase[SP1_DUB_CHORD_NOTES];
    uint32_t phase_inc[SP1_DUB_CHORD_NOTES];
    uint32_t mod_phase[SP1_DUB_CHORD_NOTES];
    uint32_t mod_inc[SP1_DUB_CHORD_NOTES];
    float blep_dt[SP1_DUB_CHORD_NOTES];     /* 24 kHz normalized phase step for PolyBLEP */
    float blep_inv_dt[SP1_DUB_CHORD_NOTES]; /* 1.0f / blep_dt (precomputed at control rate) */
    sp1_svf_t svf_l;
    sp1_svf_t svf_r;
    float amp_env;
    float filter_env;
    float amp_decay_coeff;
    float filter_decay_coeff;
    float velocity_gain;
    float prev_cl;          /* Persistent 24 kHz -> 48 kHz upsampler state L */
    float prev_cr;          /* Persistent 24 kHz -> 48 kHz upsampler state R */
    float cutoff_param;     /* p0: Filter Cutoff */
    float decay_param;      /* p1: Stab Decay / Gate */
    float res_env_param;    /* p2: Resonance + Env Mod */
    float engine_param;     /* p3: Engine / Harmonics */
    uint8_t engine;         /* sp1_dub_chord_engine_t [0..3] */
    uint8_t voicing;        /* sp1_dub_voicing_t [0..5] */
    uint8_t inversion;      /* [0..3] rotates lowest notes up +12 */
    uint8_t root_midi;      /* Current chord root MIDI note (default 48 = C3) */
    bool have_prev;         /* True once prev_cl/prev_cr holds valid prior 24 kHz sample */
    bool in_attack;         /* Smooth anti-click attack from current amp_env */
    bool active;
    uint8_t pad;
} sp1_dub_chord_t;

/* Track 3 — Root-Locked Sub Bass with legato slide & kick ducking. Static RAM: ~88 B. */
typedef struct {
    uint32_t phase;
    uint32_t gate_frames_rem;
    float current_freq_hz;
    float target_freq_hz;
    float slide_coeff;
    float amp_env;
    float amp_decay_coeff;
    float hp_z;             /* ~35 Hz DC/rumble HPF state */
    float velocity_gain;
    float tone_param;       /* p0: Sine <-> Triangle + Soft-clip Saturation */
    float decay_param;      /* p1: Decay / Gate */
    float slide_param;      /* p2: Glide / Legato slide time */
    float duck_param;       /* p3: Kick side-chain duck depth */
    bool gate_open;
    bool active;
    uint8_t pad[2];
} sp1_dub_sub_t;

/* Track 4 — Rim / Hat / Shaker Continuous Morph Percussion. Static RAM: ~112 B. */
typedef struct {
    uint32_t phase_rim1;
    uint32_t phase_rim2;
    uint32_t phase_hat[SP1_DUB_PERC_HAT_OSCS];
    uint32_t inc_hat[SP1_DUB_PERC_HAT_OSCS];
    uint32_t rng;
    sp1_svf_t svf;
    float amp_env;
    float rim_env;
    float amp_decay_coeff;
    float rim_decay_coeff;
    float velocity_gain;
    float pitch_param;      /* p0: Pitch / Tune */
    float morph_param;      /* p1: 0.0 Rim <-> 0.5 Hat <-> 1.0 Shaker */
    float decay_param;      /* p2: Decay */
    float cutoff_param;     /* p3: Filter Cutoff */
    bool active;
    uint8_t pad[3];
} sp1_dub_perc_t;

/* Surface Generator — Vinyl Crackle + Tape Hiss. Static RAM: 24 B. */
typedef struct {
    uint32_t rng;
    float level;            /* [0.0f..1.0f] global Surface amount */
    float crackle_hp_z;
    float crackle_lp_z;
    float hiss_lp_z;
    float hiss_hp_z;
} sp1_dub_surface_t;

/* Complete 4-Voice Dub Synth + 4 Channel Strips + Surface Generator.
 * Static RAM: ~688 B total (zero dynamic allocation). */
typedef struct {
    sp1_dub_kick_t kick;
    sp1_dub_chord_t chord;
    sp1_dub_sub_t sub;
    sp1_dub_perc_t perc;
    sp1_track_strip_t strips[SP1_DUB_NUM_TRACKS];
    float chord_tone_z_r;   /* Independent right-channel 1-pole tone state for stereo Chord */
    sp1_dub_surface_t surface;
    float bpm;              /* Used to tempo-scale kick side-chain duck release */
} sp1_dub_synth_t;

/* ── Public 4-Voice Dub Synth API ────────────────────────────────────────── */

void sp1_dub_voices_init(sp1_dub_synth_t *synth);
void sp1_dub_voices_load_kit(sp1_dub_synth_t *synth, uint8_t kit_idx);
void sp1_dub_voices_get_kit_preset(uint8_t kit_idx,
                                   float out_params[SP1_DUB_NUM_TRACKS][SP1_DUB_NUM_VOICE_PARAMS],
                                   uint8_t *out_voicing,
                                   float *out_surface);
void sp1_dub_voices_set_bpm(sp1_dub_synth_t *synth, float bpm);

/* Voice triggers */
void sp1_dub_voices_trigger_kick(sp1_dub_synth_t *synth, uint8_t velocity, bool accent);
void sp1_dub_voices_trigger_chord(sp1_dub_synth_t *synth,
                                  uint8_t root_midi,
                                  uint8_t velocity,
                                  bool accent);
void sp1_dub_voices_trigger_sub(sp1_dub_synth_t *synth,
                                uint8_t midi_note,
                                uint8_t velocity,
                                bool accent,
                                bool slide,
                                uint32_t gate_frames);
void sp1_dub_voices_release_sub(sp1_dub_synth_t *synth);
void sp1_dub_voices_trigger_perc(sp1_dub_synth_t *synth, uint8_t velocity, bool accent);

/* Chord voicing, engine, and inversion controls */
void sp1_dub_voices_set_chord_engine(sp1_dub_synth_t *synth, sp1_dub_chord_engine_t engine);
void sp1_dub_voices_set_chord_voicing(sp1_dub_synth_t *synth, sp1_dub_voicing_t voicing);
void sp1_dub_voices_set_chord_inversion(sp1_dub_synth_t *synth, uint8_t inversion);
void sp1_dub_voices_get_chord_notes(uint8_t root_midi,
                                    sp1_dub_voicing_t voicing,
                                    uint8_t inversion,
                                    uint8_t out_notes[SP1_DUB_CHORD_NOTES]);

/* Deep 4-param per-voice API (tracks 0..3, params 0..3) */
void sp1_dub_voices_set_voice_param(sp1_dub_synth_t *synth,
                                    uint8_t track,
                                    uint8_t param_idx,
                                    float norm_0_to_1);
float sp1_dub_voices_get_voice_param(const sp1_dub_synth_t *synth,
                                     uint8_t track,
                                     uint8_t param_idx);

/* Per-track mixer channel strip (Level, Pan, Delay Send, Tone Filter) */
void sp1_dub_voices_set_track_mix(sp1_dub_synth_t *synth,
                                  uint8_t track,
                                  float level_0_to_1,
                                  float pan_0_to_1,
                                  float delay_send_0_to_1,
                                  float tone_0_to_1);

/* Surface generator (Vinyl Crackle + Tape Hiss) */
void sp1_dub_voices_set_surface(sp1_dub_synth_t *synth, float level_0_to_1);

/**
 * Render one 48 kHz block of all 4 Dub voices + Surface generator with sample-accurate
 * trigger dispatch.
 *  - out_dry_l/r:   Dry stereo bus (required).
 *  - out_send_l/r:  Normal per-track delay send stereo bus (required).
 *  - out_throw_l/r: Optional pre-send Chord + Perc stereo bus for 100% THROW boost.
 *  - out_duck_env:  Optional per-sample Kick side-chain ducking follower [0.0f..1.0f].
 */
void sp1_dub_voices_render_block(sp1_dub_synth_t *synth,
                                 const sp1_seq_trigger_event_t *triggers,
                                 uint32_t num_triggers,
                                 float *out_dry_l,
                                 float *out_dry_r,
                                 float *out_send_l,
                                 float *out_send_r,
                                 float *out_throw_l,
                                 float *out_throw_r,
                                 float *out_duck_env,
                                 uint32_t num_frames);

#ifdef __cplusplus
}
#endif

#endif /* SP1_DSP_DUB_VOICES_H */
