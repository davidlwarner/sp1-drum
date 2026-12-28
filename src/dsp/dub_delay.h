#ifndef SP1_DSP_DUB_DELAY_H
#define SP1_DSP_DUB_DELAY_H

/**
 * @file dub_delay.h
 * @brief Pure C11 4-Line Cross-Routed Tape Dub Delay Matrix (A, B, C, D)
 *        for 48 kHz ARM Cortex-M4F (nRF52840).
 *
 * Architecture & Static SRAM Contract:
 *  - 4 mono delay lines (A, B, C, D) x 6,144 int16_t samples = 49,152 B (48.0 KB) SRAM.
 *  - Clocked at 6 kHz (8x warm tape decimation from 48 kHz) = 1,024 ms max per line
 *    (4.10 s chained), with linear-interpolated fractional read heads and 8x linear
 *    upsampling back to 48 kHz.
 *  - 5 cross-routing topologies: Chain, Stereo Parallel, Ping-Pong Pairs, Matrix/Star, Isolated.
 *  - Per-line 1-pole echo darkening LPF + 6 kHz resonant TPT SVF coloration +
 *    sp1_soft_clip() tape loop saturation.
 *  - 0.3-1.2 Hz tape wow LFO (up to +/-4 ms pitch drift), per-line echo energy followers
 *    for Mode 1 Track LEDs, and clickless Throw / Hold (+Speed) / Reverse / Purge.
 *  - Zero Zephyr headers, zero dynamic memory allocation, zero runtime division inside
 *    per-sample render loops, explicit 'f' float suffixes, C11 / C++17 compatible.
 */

#include <stdbool.h>
#include <stdint.h>

#include "dsp/drum_voices.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 4 mono lines x 6,144 int16_t = 49,152 B (48.0 KB) static SRAM */
#define SP1_DUB_DELAY_LINES             4U
#define SP1_DUB_DELAY_LINE_LEN          6144U
#define SP1_DUB_DELAY_DECIM_FACTOR      8U
#define SP1_DUB_DELAY_INV_DECIM         0.125f              /* 1.0f / 8.0f */
#define SP1_DUB_DELAY_FS_HZ             6000.0f             /* 48000 / 8 */
#define SP1_DUB_DELAY_INV_FS_HZ         0.000166666667f     /* 1.0f / 6000.0f */
#define SP1_DUB_DELAY_PHASE_SCALE_6K    715827.882667f      /* 2^32 / 6000.0f */
#define SP1_DUB_DELAY_WOW_MAX_SAMPLES   24.0f               /* +/-4.0 ms @ 6 kHz */
#define SP1_DUB_DELAY_MIN_TAP_SAMPLES   28.0f               /* > max positive wow (24) */
#define SP1_DUB_DELAY_MAX_TAP_SAMPLES   5952.0f             /* 992 ms @ 6 kHz; leaves headroom for wow + 2x xfade */

/* Purge ramp: 1,920 frames @ 48 kHz = 40.0 ms, followed by amortized 8 ms buffer clear */
#define SP1_DUB_DELAY_PURGE_FRAMES      1920U
#define SP1_DUB_DELAY_INV_PURGE_FRAMES  0.000520833333f     /* 1.0f / 1920.0f */
#define SP1_DUB_DELAY_PURGE_CHUNK       128U                /* 128 samples/line/6kHz tick = 48 ticks (8 ms) */

/* Crossfade length at Reverse / Hold loop wraparound and mode transitions: 32 ticks @ 6 kHz (~5.33 ms) */
#define SP1_DUB_DELAY_XFADE_TICKS       32U
#define SP1_DUB_DELAY_INV_XFADE_TICKS   0.03125f            /* 1.0f / 32.0f */

typedef enum {
    SP1_DUB_ROUTE_CHAIN           = 0,  /* A -> B -> C -> D -> A */
    SP1_DUB_ROUTE_STEREO_PARALLEL = 1,  /* A/C left, B/D right, gentle cross-feedback */
    SP1_DUB_ROUTE_PING_PONG       = 2,  /* A <-> B (tight) + C <-> D (cavern) */
    SP1_DUB_ROUTE_MATRIX          = 3,  /* Next neighbor (0.7) + opposite line (0.3) */
    SP1_DUB_ROUTE_ISOLATED        = 4,  /* 4 independent stereo-panned taps (no cross-bleed) */
    SP1_DUB_ROUTE_COUNT           = 5
} sp1_dub_route_t;

typedef enum {
    SP1_DUB_DIV_1_16     = 0,   /* 1.0 * 16th */
    SP1_DUB_DIV_DOT_1_16 = 1,   /* 1.5 * 16th */
    SP1_DUB_DIV_1_8      = 2,   /* 2.0 * 16th */
    SP1_DUB_DIV_DOT_1_8  = 3,   /* 3.0 * 16th (default) */
    SP1_DUB_DIV_1_4      = 4,   /* 4.0 * 16th */
    SP1_DUB_DIV_DOT_1_4  = 5,   /* 6.0 * 16th */
    SP1_DUB_DIV_COUNT    = 6
} sp1_dub_delay_div_t;

typedef enum {
    SP1_DUB_RATIO_CLASSIC  = 0, /* 1.0x, 1.5x, 2.0x, 3.0x */
    SP1_DUB_RATIO_GOLDEN   = 1, /* 1.0x, 1.25x, 1.62x, 2.0x */
    SP1_DUB_RATIO_TIGHT    = 2, /* 1.0x, 1.0x, 1.5x, 2.0x */
    SP1_DUB_RATIO_HALFTIME = 3, /* 1.0x, 2.0x, 3.0x, 4.0x */
    SP1_DUB_RATIO_COUNT    = 4
} sp1_dub_ratio_preset_t;

typedef enum {
    SP1_DUB_HOLD_OFF    = 0,
    SP1_DUB_HOLD_LINE_A = 1,    /* Freeze Line A only; B/C/D remain live */
    SP1_DUB_HOLD_ALL    = 2     /* Freeze all 4 lines */
} sp1_dub_hold_mode_t;

typedef enum {
    SP1_DUB_SPEED_HALF  = 0,    /* 0.5x (-1 octave) */
    SP1_DUB_SPEED_1X    = 1,    /* 1.0x (unity) */
    SP1_DUB_SPEED_1_5X  = 2,    /* 1.5x (+5th) */
    SP1_DUB_SPEED_2X    = 3,    /* 2.0x (+1 octave) */
    SP1_DUB_SPEED_COUNT = 4
} sp1_dub_hold_speed_t;

/* Complete 4-Line Cross-Routed Tape Dub Delay State.
 * Static RAM: 49,152 B (4 x 6,144 int16_t) + ~520 B state = ~49,672 B (~48.5 KB). */
typedef struct {
    /* 4 mono delay line buffers (49,152 B = 48.0 KB static SRAM) */
    int16_t buf[SP1_DUB_DELAY_LINES][SP1_DUB_DELAY_LINE_LEN];

    /* Per-line runtime state */
    uint32_t write_pos[SP1_DUB_DELAY_LINES];
    float tap_target[SP1_DUB_DELAY_LINES];      /* Target tap offset in 6 kHz samples */
    float tap_smooth[SP1_DUB_DELAY_LINES];      /* Slewed read-head offset for Doppler glide */
    float lp_state[SP1_DUB_DELAY_LINES];        /* 1-pole echo darkening LPF state */
    float hp_state[SP1_DUB_DELAY_LINES];        /* 1-pole ~85 Hz tape DC blocker / HPF state */
    sp1_svf_t color_svf[2];                     /* Stereo 6 kHz resonant wet-bus SVF (L/R) */
    float energy[SP1_DUB_DELAY_LINES];          /* Echo energy follower [0.0f..1.0f] */

    /* Hold / Reverse / Transition read-head state per line */
    float last_read_abs[SP1_DUB_DELAY_LINES];   /* Previous 6 kHz absolute read index */
    float loop_read_pos[SP1_DUB_DELAY_LINES];   /* Relative [0, len) in Hold; absolute in live Rev */
    float loop_xfade_pos[SP1_DUB_DELAY_LINES];  /* Secondary absolute tap for clickless crossfade */
    float loop_xfade_step[SP1_DUB_DELAY_LINES]; /* Step per 6 kHz tick for secondary xfade tap */
    float loop_anchor[SP1_DUB_DELAY_LINES];     /* Frozen window start in buf[i] */
    float loop_len[SP1_DUB_DELAY_LINES];        /* Frozen/reverse window length in 6 kHz samples */
    uint16_t xfade_rem[SP1_DUB_DELAY_LINES];    /* Remaining 6 kHz crossfade ticks */
    uint8_t line_frozen[SP1_DUB_DELAY_LINES];   /* 1 if line write is frozen */

    /* 8x decimation & upsampling state */
    uint8_t decim_cnt;
    uint8_t route;                              /* sp1_dub_route_t */
    uint8_t locked_div;                         /* sp1_dub_delay_div_t */
    uint8_t ratio_preset;                       /* sp1_dub_ratio_preset_t */
    uint8_t hold_mode;                          /* sp1_dub_hold_mode_t */
    uint8_t hold_speed;                         /* sp1_dub_hold_speed_t */
    bool free_dragging;
    bool reverse_active;
    bool throw_active;
    bool tap_initialized;
    bool svf_dirty;
    bool purge_clearing;

    float accum_in_l;
    float accum_in_r;
    float accum_throw_l;
    float accum_throw_r;
    float prev_wet_l;
    float curr_wet_l;
    float prev_wet_r;
    float curr_wet_r;

    /* Core delay parameters */
    float feedback_target;          /* [0.0f..0.92f] */
    float feedback_smooth;
    float cutoff_norm;              /* [0.0f..1.0f] echo darkening + SVF cutoff */
    float lp_coeff;                 /* Precomputed 1-pole LPF alpha at 6 kHz */
    float drive_res_norm;           /* [0.0f..1.0f] loop saturation drive + SVF Q */
    float wet_target;               /* [0.0f..1.0f] */
    float wet_smooth;
    float time_norm;                /* [0.0f..1.0f] base time fader */
    float wow_depth;                /* [0.0f..1.0f] -> up to +/-4 ms (24 samples @ 6 kHz) */
    float duck_depth;               /* [0.0f..1.0f] wet return ducking depth */

    /* Tape wow LFO state (6 kHz phase accumulator) */
    uint32_t wow_phase;
    uint32_t wow_phase_inc;

    /* Live Dub Move envelopes */
    float throw_env;                /* [0.0f..1.0f] smooth throw boost envelope */
    float hold_speed_mult;          /* 0.5f, 1.0f, 1.5f, or 2.0f */
    uint32_t purge_frames_rem;      /* > 0 while 40 ms clickless purge fade is active */
    uint32_t purge_clear_idx;       /* Amortized buffer clear progress [0..LINE_LEN] */
    float purge_gain;               /* [0.0f..1.0f] output/feedback fade during purge */
} sp1_dub_delay_t;

/* ── Public 4-Line Dub Delay API ─────────────────────────────────────────── */

void sp1_dub_delay_init(sp1_dub_delay_t *d);
void sp1_dub_delay_reset(sp1_dub_delay_t *d);

void sp1_dub_delay_set_route(sp1_dub_delay_t *d, sp1_dub_route_t route);
sp1_dub_route_t sp1_dub_delay_get_route(const sp1_dub_delay_t *d);

void sp1_dub_delay_set_params(sp1_dub_delay_t *d,
                              float feedback_0_to_1,
                              float cutoff_0_to_1,
                              float drive_res_0_to_1,
                              float wet_0_to_1);

void sp1_dub_delay_set_time(sp1_dub_delay_t *d,
                            float time_0_to_1,
                            bool free_dragging);

sp1_dub_delay_div_t sp1_dub_delay_get_div(const sp1_dub_delay_t *d);

void sp1_dub_delay_set_ratio_preset(sp1_dub_delay_t *d, sp1_dub_ratio_preset_t preset);
void sp1_dub_delay_set_ratio_norm(sp1_dub_delay_t *d, float ratio_0_to_1);
sp1_dub_ratio_preset_t sp1_dub_delay_get_ratio_preset(const sp1_dub_delay_t *d);

void sp1_dub_delay_set_wow(sp1_dub_delay_t *d, float wow_0_to_1);
void sp1_dub_delay_set_duck_depth(sp1_dub_delay_t *d, float duck_0_to_1);

/* Live Dub Moves */
void sp1_dub_delay_set_throw(sp1_dub_delay_t *d, bool active);
void sp1_dub_delay_set_hold(sp1_dub_delay_t *d, sp1_dub_hold_mode_t mode);
void sp1_dub_delay_set_hold_speed(sp1_dub_delay_t *d, sp1_dub_hold_speed_t speed);
void sp1_dub_delay_set_hold_speed_norm(sp1_dub_delay_t *d, float speed_0_to_1);
void sp1_dub_delay_set_reverse(sp1_dub_delay_t *d, bool active);
void sp1_dub_delay_trigger_purge(sp1_dub_delay_t *d);

/* Read per-line echo energy [0.0f..1.0f] for lines A, B, C, D (Mode 1 Track LEDs) */
void sp1_dub_delay_get_energy(const sp1_dub_delay_t *d, float out_energy[SP1_DUB_DELAY_LINES]);

/**
 * Render one block at 48 kHz into float stereo buffers (and optionally packed int16_t
 * interleaved PCM). Either (out_l/out_r) or out_interleaved_pcm or both may be non-NULL.
 * in_throw_l/r and in_duck_env are optional (may be NULL).
 */
void sp1_dub_delay_process_block(sp1_dub_delay_t *d,
                                 uint32_t step_16th_frames,
                                 const float *in_dry_l,
                                 const float *in_dry_r,
                                 const float *in_send_l,
                                 const float *in_send_r,
                                 const float *in_throw_l,
                                 const float *in_throw_r,
                                 const float *in_duck_env,
                                 float *out_l,
                                 float *out_r,
                                 int16_t *out_interleaved_pcm,
                                 uint32_t num_frames);

#ifdef __cplusplus
}
#endif

#endif /* SP1_DSP_DUB_DELAY_H */
