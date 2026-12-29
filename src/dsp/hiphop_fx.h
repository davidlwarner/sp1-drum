#ifndef SP1_DSP_HIPHOP_FX_H
#define SP1_DSP_HIPHOP_FX_H

/**
 * @file hiphop_fx.h
 * @brief Pure C11 48 KB SP-303/404 Master FX Bus for takt-hiphop (48 kHz ARM Cortex-M4F).
 *
 * Static SRAM Budget (~48.6 KB total — matches takt-drum and takt-dub):
 *  1. 32.0 KB Stereo Vinyl / Tape Buffer (8,192 stereo int16_t frames @ 24 kHz 2x decimation,
 *     341.3 ms real-time): powers Momentary Vinyl Brake / Tape-Stop (smooth 1.0x -> 0.0x
 *     deceleration up to ~650 ms), SP-404 DJFX Looper (tempo-synced pitch-droppable stutter),
 *     and Cassette Wow & Flutter tape wobble.
 *  2. 16.0 KB Warm Lo-Fi Tape Echo (2 x 4,096 mono int16_t taps @ 8 kHz 6x decimation,
 *     512 ms/tap): ping-pong / slapback tape echo with 1-pole darkening, soft clip, and
 *     momentary Tape Echo Throw.
 *  3. Zero-SRAM Per-Sample Master Bus Stages:
 *     - SP-303 Vinyl Sim Compressor (kick side-chain + stereo bus pump + makeup glue)
 *     - 12-Bit / SP-1200 Grit Crusher (ZOH sample-rate + bit-depth quantization)
 *     - Vinyl Crackle + Cassette Hiss generator
 *     - Warm DJ Isolator (stereo Cytomic TPT SVF, center bypass deadzone [0.45..0.55])
 *     - Division-free master soft clipper
 *
 * Real-Time & Portability Contract:
 *  - Zero Zephyr headers, zero heap allocation, strict C11 / C++17 compatible.
 *  - Zero runtime division inside 48 kHz per-sample render loops, explicit 'f' float suffixes.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "dsp/drum_voices.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 32.0 KB static SRAM: 8,192 stereo int16_t frames @ 24 kHz (2x decimation) */
#define SP1_HH_VINYL_FRAMES         8192U
#define SP1_HH_VINYL_MASK           (SP1_HH_VINYL_FRAMES - 1U)
#define SP1_HH_VINYL_DECIM          2U
#define SP1_HH_VINYL_MIN_LOOP       64U
#define SP1_HH_VINYL_MAX_LOOP       (SP1_HH_VINYL_FRAMES - 128U)
#define SP1_HH_VINYL_XFADE_FRAMES   64U
#define SP1_HH_VINYL_INV_XFADE      0.015625f /* 1.0f / 64.0f */

/* 16.0 KB static SRAM: 2 x 4,096 mono int16_t taps @ 8 kHz (6x decimation = 512 ms/tap) */
#define SP1_HH_ECHO_TAP_SAMPLES     4096U
#define SP1_HH_ECHO_TAP_MASK        (SP1_HH_ECHO_TAP_SAMPLES - 1U)
#define SP1_HH_ECHO_DECIM           6U

#define SP1_HH_ISO_DEADZONE_LOW     0.45f
#define SP1_HH_ISO_DEADZONE_HIGH    0.55f

typedef enum {
    SP1_HH_ECHO_DIV_1_16     = 0, /* 1.00 * 16th */
    SP1_HH_ECHO_DIV_DOT_1_16 = 1, /* 1.50 * 16th */
    SP1_HH_ECHO_DIV_1_8      = 2, /* 2.00 * 16th (boot default) */
    SP1_HH_ECHO_DIV_DOT_1_8  = 3, /* 3.00 * 16th */
    SP1_HH_ECHO_DIV_1_4      = 4, /* 4.00 * 16th */
    SP1_HH_ECHO_DIV_COUNT    = 5
} sp1_hh_echo_div_t;

typedef enum {
    SP1_HH_DJFX_DIV_1_8  = 0,
    SP1_HH_DJFX_DIV_1_16 = 1,
    SP1_HH_DJFX_DIV_1_32 = 2,
    SP1_HH_DJFX_DIV_COUNT = 3
} sp1_hh_djfx_div_t;

typedef struct {
    /* ── 32.0 KB Stereo Vinyl Brake / DJFX Looper / Wow Buffer (@ 24 kHz) ── */
    int16_t vinyl_buf[SP1_HH_VINYL_FRAMES * 2U];
    uint32_t vinyl_write_pos;
    uint32_t vinyl_decim_cnt;
    float vinyl_accum_l;
    float vinyl_accum_r;

    /* Vinyl Brake / Tape-Stop state */
    bool brake_active;
    bool brake_was_active;
    float brake_speed_param;    /* [0..1] -> deceleration duration ~200..620 ms */
    float brake_rate;           /* Current playback rate [1.0f -> 0.0f] */
    float brake_lag;            /* Fractional lag behind write head in 24 kHz frames */
    float brake_gain;           /* Smooth mute fade once stopped */
    float brake_release_mix;    /* [0..1] clickless crossfade back to live */
    float brake_last_l;
    float brake_last_r;

    /* SP-404 DJFX Looper state */
    bool djfx_active;
    bool djfx_was_active;
    sp1_hh_djfx_div_t djfx_div;
    float djfx_pitch;           /* [0.5f..1.0f] playback pitch (Fn + F1) */
    uint32_t djfx_loop_start;
    uint32_t djfx_loop_len;     /* In 24 kHz frames */
    float djfx_read_offset;     /* Fractional offset inside [0, djfx_loop_len) */
    float djfx_release_mix;
    float djfx_last_l;
    float djfx_last_r;

    /* Cassette Wow & Flutter LFOs */
    float wow_flutter;          /* [0..1] */
    uint32_t wow_phase;         /* ~0.55 Hz */
    uint32_t flutter_phase;     /* ~5.1 Hz */

    /* ── 16.0 KB Warm Lo-Fi Tape Echo (@ 8 kHz ping-pong / slapback) ─────── */
    int16_t echo_l[SP1_HH_ECHO_TAP_SAMPLES];
    int16_t echo_r[SP1_HH_ECHO_TAP_SAMPLES];
    uint32_t echo_write_pos;
    uint32_t echo_decim_cnt;
    float echo_in_l;
    float echo_in_r;
    float echo_prev_l;
    float echo_prev_r;
    float echo_curr_l;
    float echo_curr_r;
    float echo_lp_l;
    float echo_lp_r;
    float echo_read_delay;      /* Smoothed delay in 8 kHz samples */
    float echo_target_delay;
    sp1_hh_echo_div_t echo_div;
    float echo_feedback;        /* [0..0.90] */
    float echo_wet;             /* [0..1.0] */
    bool echo_throw;            /* Momentary Fn + T4 flood throw */
    float throw_env;

    /* ── SP-303 Vinyl Sim Compressor / Pump ──────────────────────────────── */
    float vinyl_comp;           /* [0..1] */
    float comp_env;             /* Bus level follower */
    float pump_meter;           /* Live pump activity [0..1] for LED HUD */

    /* ── 12-Bit / SP-1200 Grit Crusher ───────────────────────────────────── */
    float grit;                 /* [0..1] */
    uint32_t crush_cnt;
    uint32_t crush_hold_samples;
    float crush_held_l;
    float crush_held_r;
    float crush_q_scale;
    float crush_q_inv;

    /* ── Vinyl Crackle + Cassette Hiss ───────────────────────────────────── */
    float crackle_level;        /* [0..1] */
    uint32_t rng_state;
    float crackle_hp_z;
    float crackle_lp_z;
    float hiss_lp_z;

    /* ── Warm DJ Isolator (Stereo Cytomic TPT SVF) ───────────────────────── */
    float isolator;             /* [0..1], 0.45..0.55 bypass */
    float isolator_last;
    sp1_svf_t iso_svf_l;
    sp1_svf_t iso_svf_r;
} sp1_hh_fx_t;

void sp1_hh_fx_init(sp1_hh_fx_t *fx);
void sp1_hh_fx_reset_buffers(sp1_hh_fx_t *fx);

void sp1_hh_fx_set_main_params(sp1_hh_fx_t *fx,
                               float vinyl_comp,
                               float isolator,
                               float grit,
                               float echo_wet);

void sp1_hh_fx_set_tape_params(sp1_hh_fx_t *fx,
                               float wow_flutter,
                               float crackle_level,
                               float echo_feedback,
                               float brake_speed);

void sp1_hh_fx_set_echo_div(sp1_hh_fx_t *fx, sp1_hh_echo_div_t div);

void sp1_hh_fx_set_live_mfx(sp1_hh_fx_t *fx,
                            bool brake_active,
                            bool djfx_active,
                            sp1_hh_djfx_div_t djfx_div,
                            float djfx_pitch,
                            bool echo_throw);

float sp1_hh_fx_get_pump_meter(const sp1_hh_fx_t *fx);
float sp1_hh_fx_get_brake_rate(const sp1_hh_fx_t *fx);

/* Process one 48 kHz audio block through Tape Echo -> SP-303 Comp -> Grit ->
 * Crackle -> DJ Isolator -> Vinyl Brake/DJFX/Wow -> Master Soft-Clip -> PCM16. */
void sp1_hh_fx_process_block(sp1_hh_fx_t *fx,
                             uint32_t step_16th_frames,
                             const float *dry_l,
                             const float *dry_r,
                             const float *send_l,
                             const float *send_r,
                             const float *throw_l,
                             const float *throw_r,
                             const float *kick_duck_env,
                             float *out_l,
                             float *out_r,
                             int16_t *interleaved_pcm,
                             uint32_t num_frames);

#ifdef __cplusplus
}
#endif

#endif /* SP1_DSP_HIPHOP_FX_H */
