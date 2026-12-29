#ifndef SP1_DSP_HIPHOP_VOICES_H
#define SP1_DSP_HIPHOP_VOICES_H

/**
 * @file hiphop_voices.h
 * @brief Pure C11 4-Voice Lo-Fi Hip-Hop Synthesis Engine for takt-hiphop (48 kHz ARM Cortex-M4F).
 *
 * Voices:
 *  - Track 1 (0): Dusty Kick / 808 Boom (morphs from punchy MPC/SP-1200 knock to sustained
 *                 808 sub boom + exports per-sample side-chain kick_duck_env follower).
 *  - Track 2 (1): Boom-Bap Snare / Clap / Woody Rim morph (velocity-responsive ghost notes,
 *                 tuned drum body + band-passed wire snap + rim ping).
 *  - Track 3 (2): Swung Hat / Lo-Fi Shaker morph (4 inharmonic metallic oscs + air noise
 *                 through resonant Cytomic SVF, chokes on retrigger).
 *  - Track 4 (3): Dusty Lo-Fi Chords (4-note paraphonic voice: Rhodes EP, Wurlitzer Bite,
 *                 Tape Brass, Lo-Fi Organ; 6 jazz voicings; subtle strum stagger; optional
 *                 -1 octave warm Root Bass Layer; shared stereo Cytomic TPT SVF).
 *
 * Real-Time & Portability Contract:
 *  - Zero Zephyr headers, zero heap allocation, strict C11 / C++17 compatible.
 *  - Reuses k_sine_lut_256, k_wavefold_lut_256, sp1_soft_clip, sp1_xorshift32_noise,
 *    and sp1_svf_t from dsp/drum_voices.h.
 *  - Zero runtime division inside 48 kHz per-sample render loops, explicit 'f' float suffixes.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "dsp/drum_voices.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SP1_HH_NUM_TRACKS       4U
#define SP1_HH_NUM_KITS         4U
#define SP1_HH_NUM_VOICE_PARAMS 4U
#define SP1_HH_CHORD_NOTES      4U
#define SP1_HH_HAT_OSCS         4U

typedef enum {
    SP1_HH_TRACK_KICK  = 0,
    SP1_HH_TRACK_SNARE = 1,
    SP1_HH_TRACK_HAT   = 2,
    SP1_HH_TRACK_CHORD = 3
} sp1_hh_track_t;

typedef enum {
    SP1_HH_ENGINE_RHODES     = 0, /* Warm electric piano + bell tine + gentle stereo tremolo */
    SP1_HH_ENGINE_WURLI      = 1, /* Soft-clipped asymmetric reed warmth + bark transient */
    SP1_HH_ENGINE_TAPE_BRASS = 2, /* Detuned warm saw pad with soft swell attack */
    SP1_HH_ENGINE_LOFI_ORGAN = 3, /* Hollow 16'/8'/4' drawbar additive stack */
    SP1_HH_ENGINE_COUNT      = 4
} sp1_hh_chord_engine_t;

typedef enum {
    SP1_HH_VOICING_MIN9  = 0, /* 0, 3, 7, 14 */
    SP1_HH_VOICING_MAJ9  = 1, /* 0, 4, 7, 14 */
    SP1_HH_VOICING_DOM9  = 2, /* 0, 4, 10, 14 */
    SP1_HH_VOICING_MIN7  = 3, /* 0, 3, 7, 10 */
    SP1_HH_VOICING_MAJ7  = 4, /* 0, 4, 7, 11 */
    SP1_HH_VOICING_SUS4  = 5, /* 0, 5, 7, 12 */
    SP1_HH_VOICING_COUNT = 6
} sp1_hh_voicing_t;

typedef struct {
    uint32_t phase;
    float amp_env;
    float pitch_env;
    float knock_env;
    float duck_env;
    float lp_z;
    float amp_decay_coeff;
    float pitch_decay_coeff;
    float knock_decay_coeff;
    float duck_release_coeff;
    float base_hz;
    float pitch_drop_hz;
    float drive;
    float knock_amt;
    float morph_808;
    float velocity;
    bool active;
} sp1_hh_kick_t;

typedef struct {
    uint32_t body_phase;
    uint32_t body_inc;
    uint32_t rim_phase;
    uint32_t rim_inc;
    float body_env;
    float noise_env;
    float clap_env;
    float rim_env;
    float body_decay;
    float noise_decay;
    float rim_decay;
    uint32_t clap_timer;
    uint8_t clap_bursts;
    float morph;       /* 0.0 = Boom-Bap Snare, 0.5 = Clap Crunch, 1.0 = Woody Rim */
    float snap;
    float velocity;
    sp1_svf_t noise_svf;
    bool active;
} sp1_hh_snare_t;

typedef struct {
    uint32_t osc_phase[SP1_HH_HAT_OSCS];
    uint32_t osc_inc[SP1_HH_HAT_OSCS];
    float amp_env;
    float attack_env;
    float decay_coeff;
    float morph;       /* 0.0 = Dusty Metallic Hat, 1.0 = Filtered Lo-Fi Shaker */
    float velocity;
    sp1_svf_t svf;
    bool active;
} sp1_hh_hat_t;

typedef struct {
    uint32_t phase[SP1_HH_CHORD_NOTES];
    uint32_t inc[SP1_HH_CHORD_NOTES];
    uint16_t strum_wait[SP1_HH_CHORD_NOTES];
    float note_env[SP1_HH_CHORD_NOTES];
    float tine_env[SP1_HH_CHORD_NOTES];

    /* Optional -1 octave warm Root Bass Layer */
    uint32_t bass_phase;
    uint32_t bass_inc;
    float bass_env;
    float bass_decay;

    float filt_env;
    float amp_decay;
    float tine_decay;
    float filt_decay;
    float attack_rate;

    uint32_t trem_phase;
    float velocity;
    float cutoff_hz;
    float env_depth_hz;
    float q;
    float root_bass_level;  /* [0..1] */
    float stereo_spread;    /* [0..1] */
    float warmth;           /* [0..1] */
    sp1_hh_chord_engine_t engine;
    sp1_hh_voicing_t voicing;
    uint8_t root_midi;
    uint8_t note_attacking; /* 4-bit mask: bit n set while note n is in attack phase */

    sp1_svf_t svf_l;
    sp1_svf_t svf_r;
    bool active;
} sp1_hh_chord_t;

typedef struct {
    float level;
    float pan_l;
    float pan_r;
    float echo_send;
    float tone;         /* [0..1], 0.45..0.55 bypass */
    float tone_z;
    float tone_z_r;     /* Stereo right-channel 1-pole state for Track 4 chords */
    float tone_g;
    float duck_depth;   /* Kick side-chain pump depth per track */
} sp1_hh_strip_t;

typedef struct {
    sp1_hh_kick_t kick;
    sp1_hh_snare_t snare;
    sp1_hh_hat_t hat;
    sp1_hh_chord_t chord;
    sp1_hh_strip_t strip[SP1_HH_NUM_TRACKS];
    float voice_params[SP1_HH_NUM_TRACKS][SP1_HH_NUM_VOICE_PARAMS];
    float bpm;
    uint8_t active_kit;
    uint32_t rng_state;
} sp1_hh_synth_t;

void sp1_hh_voices_init(sp1_hh_synth_t *synth);
void sp1_hh_voices_load_kit(sp1_hh_synth_t *synth, uint8_t kit_index);
void sp1_hh_voices_get_kit_params(uint8_t kit_index,
                                  float out_params[SP1_HH_NUM_TRACKS][SP1_HH_NUM_VOICE_PARAMS]);
void sp1_hh_voices_set_bpm(sp1_hh_synth_t *synth, float bpm);

void sp1_hh_voices_set_voice_param(sp1_hh_synth_t *synth,
                                   uint8_t track,
                                   uint8_t param_idx,
                                   float value_0_to_1);

void sp1_hh_voices_set_chord_config(sp1_hh_synth_t *synth,
                                    sp1_hh_chord_engine_t engine,
                                    float root_bass_level,
                                    float stereo_spread);

void sp1_hh_voices_set_track_mix(sp1_hh_synth_t *synth,
                                 uint8_t track,
                                 float level,
                                 float pan_0_to_1,
                                 float echo_send,
                                 float tone_0_to_1,
                                 float duck_depth);

void sp1_hh_voices_trigger_track(sp1_hh_synth_t *synth,
                                 uint8_t track,
                                 uint8_t midi_note,
                                 uint8_t voicing_or_step,
                                 float velocity,
                                 bool accent);

/* Render one 48 kHz block of all 4 hip-hop voices into dry, echo-send, throw-bus,
 * and kick side-chain ducking envelope buffers. */
void sp1_hh_voices_render_block(sp1_hh_synth_t *synth,
                                const sp1_seq_trigger_event_t *triggers,
                                uint32_t trigger_count,
                                float *dry_l,
                                float *dry_r,
                                float *send_l,
                                float *send_r,
                                float *throw_l,
                                float *throw_r,
                                float *kick_duck_env,
                                uint32_t num_frames);

#ifdef __cplusplus
}
#endif

#endif /* SP1_DSP_HIPHOP_VOICES_H */
