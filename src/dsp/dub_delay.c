#include "dsp/dub_delay.h"

#include <stddef.h>
#include <string.h>

/* Musical base divisions for Line A in multiples of one 16th note */
static const float k_dub_div_16th_mult[SP1_DUB_DIV_COUNT] = {
    1.0f,   /* 1/16 */
    1.5f,   /* dotted 1/16 */
    2.0f,   /* 1/8 */
    3.0f,   /* dotted 1/8 */
    4.0f,   /* 1/4 */
    6.0f    /* dotted 1/4 */
};

/* Curated spread ratios across lines A, B, C, D */
static const float k_dub_ratios[SP1_DUB_RATIO_COUNT][SP1_DUB_DELAY_LINES] = {
    { 1.0f, 1.5f,  2.0f,  3.0f },   /* Dub Classic */
    { 1.0f, 1.25f, 1.62f, 2.0f },   /* Golden */
    { 1.0f, 1.0f,  1.5f,  2.0f },   /* Tight */
    { 1.0f, 2.0f,  3.0f,  4.0f }    /* Half-Time */
};

static const float k_hold_speed_mults[SP1_DUB_SPEED_COUNT] = {
    0.5f,
    1.0f,
    1.5f,
    2.0f
};

/* Fixed phase offsets (0, 90, 180, 270 deg) for stereo tape wow across lines A-D */
static const uint32_t k_wow_phase_offset[SP1_DUB_DELAY_LINES] = {
    0x00000000U,
    0x40000000U,
    0x80000000U,
    0xC0000000U
};

static inline float clampf_dub(float x, float lo, float hi) {
    if (x < lo) {
        return lo;
    }
    if (x > hi) {
        return hi;
    }
    return x;
}

#if defined(__GNUC__) || defined(__clang__)
#define SP1_DUB_DELAY_NOINLINE __attribute__((noinline))
#else
#define SP1_DUB_DELAY_NOINLINE
#endif

static inline float wrap_line_pos(float pos) {
    const float len = (float)SP1_DUB_DELAY_LINE_LEN;
    if (pos < 0.0f) {
        pos += len;
        if (pos < 0.0f) {
            pos += len;
        }
    } else if (pos >= len) {
        pos -= len;
        if (pos >= len) {
            pos -= len;
        }
    }
    return pos;
}

static inline float read_line_interp(const int16_t *buf, float pos) {
    const float wrapped = wrap_line_pos(pos);
    uint32_t i0 = (uint32_t)wrapped;
    if (i0 >= SP1_DUB_DELAY_LINE_LEN) {
        i0 = 0U;
    }
    uint32_t i1 = i0 + 1U;
    if (i1 >= SP1_DUB_DELAY_LINE_LEN) {
        i1 = 0U;
    }
    const float frac = wrapped - (float)i0;
    const int32_t s0 = (int32_t)buf[i0];
    const int32_t s1 = (int32_t)buf[i1];
    return ((float)s0 + ((float)(s1 - s0) * frac)) * 3.0518509e-5f; /* 1.0f / 32767.0f */
}

/* Branchless conversion for signals already bounded to [-1.0f, +1.0f] by sp1_soft_clip(). */
static inline int16_t clipped_to_i16(float x) {
    return (int16_t)(x * 32767.0f);
}

static inline int16_t float_to_i16_sat(float x) {
    const float clamped = clampf_dub(x, -1.0f, 1.0f);
    return (int16_t)(clamped * 32767.0f);
}

/* Block-rate 6 kHz Cytomic TPT SVF coefficient update (never called per-sample) */
static void update_svf_6k(sp1_svf_t *f, float cutoff_hz, float q) {
    float w = cutoff_hz * SP1_DUB_DELAY_INV_FS_HZ;
    if (w < 0.015f) {
        w = 0.015f;     /* 90 Hz floor @ 6 kHz */
    }
    if (w > 0.40f) {
        w = 0.40f;      /* 2400 Hz ceiling @ 6 kHz */
    }
    q = clampf_dub(q, 0.707f, 4.5f);

    const float x = 3.14159265f * w;
    const float x2 = x * x;
    const float g = (x * (15.0f - x2)) / (15.0f - (6.0f * x2));
    const float k = 1.0f / q;
    f->k = k;
    f->a1 = 1.0f / (1.0f + (g * (g + k)));
    f->a2 = g * f->a1;
    f->a3 = g * f->a2;
}

static void refresh_filter_coeffs(sp1_dub_delay_t *d) {
    /* Exponential-like mapping: cutoff_norm [0..1] -> 220 Hz .. 2400 Hz @ 6 kHz */
    const float c = d->cutoff_norm;
    const float c2 = c * c;
    const float cutoff_hz = 220.0f + (2180.0f * c2);
    const float q = 0.75f + (2.85f * d->drive_res_norm);

    /* 1-pole darkening LPF alpha at 6 kHz: [0.16f .. 0.92f] */
    d->lp_coeff = 0.16f + (0.76f * (0.35f * c + 0.65f * c2));

    update_svf_6k(&d->color_svf[0], cutoff_hz, q);
    update_svf_6k(&d->color_svf[1], cutoff_hz, q);
    d->svf_dirty = false;
}

static void update_wow_rate(sp1_dub_delay_t *d) {
    /* 0.3 Hz at low wow up to 1.2 Hz at max wow */
    const float hz = 0.3f + (0.9f * d->wow_depth);
    d->wow_phase_inc = (uint32_t)(hz * SP1_DUB_DELAY_PHASE_SCALE_6K);
}

static void update_target_taps(sp1_dub_delay_t *d, uint32_t step_16th_frames) {
    if (step_16th_frames < 64U) {
        step_16th_frames = 6000U; /* Fallback ~120 BPM (125 ms 16th) */
    }
    const float step_6k = (float)step_16th_frames * SP1_DUB_DELAY_INV_DECIM;

    float base_samples;
    if (d->free_dragging) {
        /* Continuous time sweep: 0.75x .. 6.25x of a 16th note */
        const float mult = 0.75f + (5.5f * d->time_norm);
        base_samples = step_6k * mult;
    } else {
        base_samples = step_6k * k_dub_div_16th_mult[d->locked_div];
    }

    const float *ratios = k_dub_ratios[d->ratio_preset];
    for (uint32_t i = 0U; i < SP1_DUB_DELAY_LINES; ++i) {
        float t = base_samples * ratios[i];
        t = clampf_dub(t, SP1_DUB_DELAY_MIN_TAP_SAMPLES, SP1_DUB_DELAY_MAX_TAP_SAMPLES);
        d->tap_target[i] = t;
        if (!d->tap_initialized) {
            d->tap_smooth[i] = t;
        }
    }
    d->tap_initialized = true;
}

static void arm_transition_xfade(sp1_dub_delay_t *d, uint32_t line_idx, float old_step) {
    d->loop_xfade_pos[line_idx] = d->last_read_abs[line_idx];
    d->loop_xfade_step[line_idx] = old_step;
    d->xfade_rem[line_idx] = SP1_DUB_DELAY_XFADE_TICKS;
}

static void capture_loop_window(sp1_dub_delay_t *d, uint32_t line_idx) {
    float len = clampf_dub(d->tap_smooth[line_idx],
                           (float)(SP1_DUB_DELAY_XFADE_TICKS * 2U),
                           SP1_DUB_DELAY_MAX_TAP_SAMPLES);
    /* Leave 96 samples of headroom before write_pos so max wow (+24) + max 2x xfade (+64)
     * never crosses the write_pos ring-buffer discontinuity in either direction. */
    const float anchor = wrap_line_pos((float)d->write_pos[line_idx] - len - 96.0f);
    d->loop_anchor[line_idx] = anchor;
    d->loop_len[line_idx] = len;
    d->loop_read_pos[line_idx] = d->reverse_active ? (len - 1.0f) : 0.0f;
}

void sp1_dub_delay_init(sp1_dub_delay_t *d) {
    if (d == NULL) {
        return;
    }
    memset(d, 0, sizeof(*d));

    d->route = (uint8_t)SP1_DUB_ROUTE_CHAIN;
    d->locked_div = (uint8_t)SP1_DUB_DIV_DOT_1_8;
    d->ratio_preset = (uint8_t)SP1_DUB_RATIO_CLASSIC;
    d->hold_mode = (uint8_t)SP1_DUB_HOLD_OFF;
    d->hold_speed = (uint8_t)SP1_DUB_SPEED_1X;
    d->hold_speed_mult = 1.0f;

    d->feedback_target = 0.52f;
    d->feedback_smooth = 0.52f;
    d->cutoff_norm = 0.62f;
    d->drive_res_norm = 0.30f;
    d->wet_target = 0.48f;
    d->wet_smooth = 0.48f;
    d->time_norm = 0.55f;
    d->wow_depth = 0.25f;
    d->duck_depth = 0.28f;
    d->purge_gain = 1.0f;

    for (uint32_t i = 0U; i < SP1_DUB_DELAY_LINES; ++i) {
        d->tap_target[i] = 750.0f * k_dub_ratios[SP1_DUB_RATIO_CLASSIC][i];
        d->tap_smooth[i] = d->tap_target[i];
        d->loop_len[i] = d->tap_smooth[i];
        d->last_read_abs[i] = wrap_line_pos(-d->tap_smooth[i]);
    }

    refresh_filter_coeffs(d);
    update_wow_rate(d);
}

void sp1_dub_delay_reset(sp1_dub_delay_t *d) {
    if (d == NULL) {
        return;
    }
    memset(d->buf, 0, sizeof(d->buf));
    for (uint32_t i = 0U; i < SP1_DUB_DELAY_LINES; ++i) {
        d->write_pos[i] = 0U;
        d->lp_state[i] = 0.0f;
        d->hp_state[i] = 0.0f;
        d->energy[i] = 0.0f;
        d->xfade_rem[i] = 0U;
        d->line_frozen[i] = 0U;
        d->last_read_abs[i] = wrap_line_pos(-d->tap_smooth[i]);
    }
    sp1_svf_reset(&d->color_svf[0]);
    sp1_svf_reset(&d->color_svf[1]);
    d->decim_cnt = 0U;
    d->accum_in_l = 0.0f;
    d->accum_in_r = 0.0f;
    d->accum_throw_l = 0.0f;
    d->accum_throw_r = 0.0f;
    d->prev_wet_l = 0.0f;
    d->curr_wet_l = 0.0f;
    d->prev_wet_r = 0.0f;
    d->curr_wet_r = 0.0f;
    d->hold_mode = (uint8_t)SP1_DUB_HOLD_OFF;
    d->reverse_active = false;
    d->throw_active = false;
    d->throw_env = 0.0f;
    d->purge_frames_rem = 0U;
    d->purge_clearing = false;
    d->purge_clear_idx = 0U;
    d->purge_gain = 1.0f;
}

void sp1_dub_delay_set_route(sp1_dub_delay_t *d, sp1_dub_route_t route) {
    if (d == NULL) {
        return;
    }
    if ((uint32_t)route >= (uint32_t)SP1_DUB_ROUTE_COUNT) {
        route = SP1_DUB_ROUTE_CHAIN;
    }
    d->route = (uint8_t)route;
}

sp1_dub_route_t sp1_dub_delay_get_route(const sp1_dub_delay_t *d) {
    if (d == NULL) {
        return SP1_DUB_ROUTE_CHAIN;
    }
    return (sp1_dub_route_t)d->route;
}

void sp1_dub_delay_set_params(sp1_dub_delay_t *d,
                              float feedback_0_to_1,
                              float cutoff_0_to_1,
                              float drive_res_0_to_1,
                              float wet_0_to_1) {
    if (d == NULL) {
        return;
    }
    /* Cap base feedback at 0.92f so Throw (+0.18f -> clamped 0.96f) + soft-clip stays musical */
    d->feedback_target = clampf_dub(feedback_0_to_1, 0.0f, 0.92f);
    const float new_cutoff = clampf_dub(cutoff_0_to_1, 0.0f, 1.0f);
    const float new_drive = clampf_dub(drive_res_0_to_1, 0.0f, 1.0f);
    if (fabsf(new_cutoff - d->cutoff_norm) > 1.0e-4f ||
        fabsf(new_drive - d->drive_res_norm) > 1.0e-4f) {
        d->cutoff_norm = new_cutoff;
        d->drive_res_norm = new_drive;
        d->svf_dirty = true;
    }
    d->wet_target = clampf_dub(wet_0_to_1, 0.0f, 1.0f);
}

void sp1_dub_delay_set_time(sp1_dub_delay_t *d,
                            float time_0_to_1,
                            bool free_dragging) {
    if (d == NULL) {
        return;
    }
    d->time_norm = clampf_dub(time_0_to_1, 0.0f, 1.0f);
    d->free_dragging = free_dragging;

    /* Quantize nearest musical division [0..5] */
    uint32_t div = (uint32_t)((d->time_norm * (float)(SP1_DUB_DIV_COUNT - 1U)) + 0.5f);
    if (div >= SP1_DUB_DIV_COUNT) {
        div = SP1_DUB_DIV_COUNT - 1U;
    }
    d->locked_div = (uint8_t)div;
}

sp1_dub_delay_div_t sp1_dub_delay_get_div(const sp1_dub_delay_t *d) {
    if (d == NULL) {
        return SP1_DUB_DIV_DOT_1_8;
    }
    return (sp1_dub_delay_div_t)d->locked_div;
}

void sp1_dub_delay_set_ratio_preset(sp1_dub_delay_t *d, sp1_dub_ratio_preset_t preset) {
    if (d == NULL) {
        return;
    }
    if ((uint32_t)preset >= (uint32_t)SP1_DUB_RATIO_COUNT) {
        preset = SP1_DUB_RATIO_CLASSIC;
    }
    d->ratio_preset = (uint8_t)preset;
}

void sp1_dub_delay_set_ratio_norm(sp1_dub_delay_t *d, float ratio_0_to_1) {
    if (d == NULL) {
        return;
    }
    const float r = clampf_dub(ratio_0_to_1, 0.0f, 1.0f);
    uint32_t idx = (uint32_t)(r * (float)SP1_DUB_RATIO_COUNT);
    if (idx >= SP1_DUB_RATIO_COUNT) {
        idx = SP1_DUB_RATIO_COUNT - 1U;
    }
    d->ratio_preset = (uint8_t)idx;
}

sp1_dub_ratio_preset_t sp1_dub_delay_get_ratio_preset(const sp1_dub_delay_t *d) {
    if (d == NULL) {
        return SP1_DUB_RATIO_CLASSIC;
    }
    return (sp1_dub_ratio_preset_t)d->ratio_preset;
}

void sp1_dub_delay_set_wow(sp1_dub_delay_t *d, float wow_0_to_1) {
    if (d == NULL) {
        return;
    }
    d->wow_depth = clampf_dub(wow_0_to_1, 0.0f, 1.0f);
    update_wow_rate(d);
}

void sp1_dub_delay_set_duck_depth(sp1_dub_delay_t *d, float duck_0_to_1) {
    if (d == NULL) {
        return;
    }
    d->duck_depth = clampf_dub(duck_0_to_1, 0.0f, 1.0f);
}

void sp1_dub_delay_set_throw(sp1_dub_delay_t *d, bool active) {
    if (d == NULL) {
        return;
    }
    d->throw_active = active;
}

void sp1_dub_delay_set_hold(sp1_dub_delay_t *d, sp1_dub_hold_mode_t mode) {
    if (d == NULL) {
        return;
    }
    if ((uint32_t)mode > (uint32_t)SP1_DUB_HOLD_ALL) {
        mode = SP1_DUB_HOLD_OFF;
    }
    if (d->hold_mode == (uint8_t)mode) {
        return;
    }

    for (uint32_t i = 0U; i < SP1_DUB_DELAY_LINES; ++i) {
        const uint8_t want_frozen =
            (mode == SP1_DUB_HOLD_ALL) ||
            (mode == SP1_DUB_HOLD_LINE_A && i == 0U) ? 1U : 0U;
        if (want_frozen != d->line_frozen[i]) {
            const float old_step = d->line_frozen[i]
                ? (d->reverse_active ? -d->hold_speed_mult : d->hold_speed_mult)
                : (d->reverse_active ? -1.0f : 1.0f);
            arm_transition_xfade(d, i, old_step);

            if (want_frozen) {
                capture_loop_window(d, i);
            } else if (d->reverse_active) {
                capture_loop_window(d, i);
                d->loop_read_pos[i] = wrap_line_pos((float)d->write_pos[i] - 28.0f);
            }
            d->line_frozen[i] = want_frozen;
        }
    }
    d->hold_mode = (uint8_t)mode;
}

void sp1_dub_delay_set_hold_speed(sp1_dub_delay_t *d, sp1_dub_hold_speed_t speed) {
    if (d == NULL) {
        return;
    }
    if ((uint32_t)speed >= (uint32_t)SP1_DUB_SPEED_COUNT) {
        speed = SP1_DUB_SPEED_1X;
    }
    d->hold_speed = (uint8_t)speed;
    d->hold_speed_mult = k_hold_speed_mults[speed];
}

void sp1_dub_delay_set_hold_speed_norm(sp1_dub_delay_t *d, float speed_0_to_1) {
    if (d == NULL) {
        return;
    }
    const float s = clampf_dub(speed_0_to_1, 0.0f, 1.0f);
    uint32_t idx = (uint32_t)(s * (float)SP1_DUB_SPEED_COUNT);
    if (idx >= SP1_DUB_SPEED_COUNT) {
        idx = SP1_DUB_SPEED_COUNT - 1U;
    }
    sp1_dub_delay_set_hold_speed(d, (sp1_dub_hold_speed_t)idx);
}

void sp1_dub_delay_set_reverse(sp1_dub_delay_t *d, bool active) {
    if (d == NULL) {
        return;
    }
    if (d->reverse_active == active) {
        return;
    }
    const bool prev_rev = d->reverse_active;
    d->reverse_active = active;
    for (uint32_t i = 0U; i < SP1_DUB_DELAY_LINES; ++i) {
        const float old_step = d->line_frozen[i]
            ? (prev_rev ? -d->hold_speed_mult : d->hold_speed_mult)
            : (prev_rev ? -1.0f : 1.0f);
        arm_transition_xfade(d, i, old_step);

        if (active && !d->line_frozen[i]) {
            capture_loop_window(d, i);
            /* Live (non-frozen) reverse uses absolute buffer coordinates with >24 wow headroom */
            d->loop_read_pos[i] = wrap_line_pos((float)d->write_pos[i] - 28.0f);
        }
    }
}

void sp1_dub_delay_trigger_purge(sp1_dub_delay_t *d) {
    if (d == NULL) {
        return;
    }
    /* Auto-release Hold mode so the delay immediately accepts fresh audio after Purge */
    d->hold_mode = (uint8_t)SP1_DUB_HOLD_OFF;
    for (uint32_t i = 0U; i < SP1_DUB_DELAY_LINES; ++i) {
        d->line_frozen[i] = 0U;
    }
    /* Ignore re-triggers while already fading down or clearing to prevent a gain jump/click */
    if (d->purge_clearing || d->purge_frames_rem > 0U) {
        return;
    }
    d->purge_clear_idx = 0U;
    d->purge_frames_rem = SP1_DUB_DELAY_PURGE_FRAMES;
}

void sp1_dub_delay_get_energy(const sp1_dub_delay_t *d,
                              float out_energy[SP1_DUB_DELAY_LINES]) {
    if (out_energy == NULL) {
        return;
    }
    if (d == NULL) {
        for (uint32_t i = 0U; i < SP1_DUB_DELAY_LINES; ++i) {
            out_energy[i] = 0.0f;
        }
        return;
    }
    for (uint32_t i = 0U; i < SP1_DUB_DELAY_LINES; ++i) {
        out_energy[i] = d->energy[i];
    }
}

/* Cold path for Hold (+Speed), Reverse, or active transition crossfade */
static SP1_DUB_DELAY_NOINLINE float read_delay_line_6k_special(sp1_dub_delay_t *d,
                                                               uint32_t i,
                                                               float wow_offset) {
    const bool frozen = (d->line_frozen[i] != 0U);
    const bool rev = d->reverse_active;
    float primary_abs;
    float primary;

    if (!frozen && !rev) {
        d->tap_smooth[i] += 0.008f * (d->tap_target[i] - d->tap_smooth[i]);
        const float offset = clampf_dub(d->tap_smooth[i] + wow_offset,
                                        4.0f,
                                        SP1_DUB_DELAY_MAX_TAP_SAMPLES + SP1_DUB_DELAY_WOW_MAX_SAMPLES);
        primary_abs = wrap_line_pos((float)d->write_pos[i] - offset);
        primary = read_line_interp(d->buf[i], primary_abs);
    } else if (frozen) {
        float len = d->loop_len[i];
        if (len < (float)(SP1_DUB_DELAY_XFADE_TICKS * 2U)) {
            len = (float)(SP1_DUB_DELAY_XFADE_TICKS * 2U);
        }
        const float step = d->hold_speed_mult;
        const float anchor = d->loop_anchor[i];

        primary_abs = wrap_line_pos(anchor + d->loop_read_pos[i] + wow_offset);
        primary = read_line_interp(d->buf[i], primary_abs);

        if (rev) {
            d->loop_read_pos[i] -= step;
            if (d->loop_read_pos[i] < 0.0f) {
                d->loop_xfade_pos[i] = primary_abs;
                d->loop_xfade_step[i] = -step;
                d->loop_read_pos[i] += len;
                if (d->loop_read_pos[i] < 0.0f) {
                    d->loop_read_pos[i] = 0.0f;
                }
                d->xfade_rem[i] = SP1_DUB_DELAY_XFADE_TICKS;
            }
        } else {
            d->loop_read_pos[i] += step;
            if (d->loop_read_pos[i] >= len) {
                d->loop_xfade_pos[i] = primary_abs;
                d->loop_xfade_step[i] = step;
                d->loop_read_pos[i] -= len;
                if (d->loop_read_pos[i] >= len) {
                    d->loop_read_pos[i] = 0.0f;
                }
                d->xfade_rem[i] = SP1_DUB_DELAY_XFADE_TICKS;
            }
        }
    } else {
        /* Live (non-frozen) Reverse: absolute index stepping backward at -1.0 sample/tick */
        float len = d->loop_len[i];
        if (len < (float)(SP1_DUB_DELAY_XFADE_TICKS * 2U)) {
            len = (float)(SP1_DUB_DELAY_XFADE_TICKS * 2U);
        }
        const float abs_pos = d->loop_read_pos[i];
        primary_abs = wrap_line_pos(abs_pos + wow_offset);
        primary = read_line_interp(d->buf[i], primary_abs);

        const float next_pos = wrap_line_pos(abs_pos - 1.0f);
        float dist_behind_write = (float)d->write_pos[i] - next_pos;
        if (dist_behind_write < 0.0f) {
            dist_behind_write += (float)SP1_DUB_DELAY_LINE_LEN;
        }
        if (dist_behind_write >= len || dist_behind_write < 28.0f) {
            d->loop_xfade_pos[i] = primary_abs;
            d->loop_xfade_step[i] = -1.0f;
            d->loop_read_pos[i] = wrap_line_pos((float)d->write_pos[i] - 28.0f);
            d->xfade_rem[i] = SP1_DUB_DELAY_XFADE_TICKS;
        } else {
            d->loop_read_pos[i] = next_pos;
        }
    }

    d->last_read_abs[i] = primary_abs;

    float out = primary;
    if (d->xfade_rem[i] > 0U) {
        const float fade_out = (float)d->xfade_rem[i] * SP1_DUB_DELAY_INV_XFADE_TICKS;
        const float old_s = read_line_interp(d->buf[i], d->loop_xfade_pos[i]);
        out = (primary * (1.0f - fade_out)) + (old_s * fade_out);
        d->loop_xfade_pos[i] = wrap_line_pos(d->loop_xfade_pos[i] + d->loop_xfade_step[i]);
        d->xfade_rem[i]--;
    }

    return out;
}

/* Execute one 6 kHz tick of the 4-line cross-routed tape delay matrix (NOINLINE for ICACHE) */
static SP1_DUB_DELAY_NOINLINE void process_matrix_tick_6k(sp1_dub_delay_t *d,
                                                          const float wow_blk[SP1_DUB_DELAY_LINES],
                                                          float peak_line[SP1_DUB_DELAY_LINES],
                                                          float in_l,
                                                          float in_r,
                                                          float throw_l,
                                                          float throw_r,
                                                          float *out_wet_l,
                                                          float *out_wet_r) {
    /* Amortized silent buffer clear after Purge fade finishes (zero CPU spike) */
    if (d->purge_clearing) {
        uint32_t end = d->purge_clear_idx + SP1_DUB_DELAY_PURGE_CHUNK;
        if (end > SP1_DUB_DELAY_LINE_LEN) {
            end = SP1_DUB_DELAY_LINE_LEN;
        }
        const uint32_t count = end - d->purge_clear_idx;
        for (uint32_t i = 0U; i < SP1_DUB_DELAY_LINES; ++i) {
            memset(&d->buf[i][d->purge_clear_idx], 0, (size_t)count * sizeof(int16_t));
        }
        d->purge_clear_idx = end;
        if (d->purge_clear_idx >= SP1_DUB_DELAY_LINE_LEN) {
            d->purge_clearing = false;
            d->purge_clear_idx = 0U;
            d->purge_gain = 1.0f;
        }
        *out_wet_l = 0.0f;
        *out_wet_r = 0.0f;
        return;
    }

    /* Smooth throw envelope at 6 kHz (fast attack ~8 ms, smooth release ~120 ms) */
    const float throw_target = d->throw_active ? 1.0f : 0.0f;
    const float throw_coeff = d->throw_active ? 0.025f : 0.0022f;
    float throw_env = d->throw_env + (throw_coeff * (throw_target - d->throw_env));
    if (throw_env < 1.0e-5f) {
        throw_env = 0.0f;
    }
    d->throw_env = throw_env;

    /* Smooth feedback & wet at 6 kHz */
    const float fb_smooth = d->feedback_smooth + (0.015f * (d->feedback_target - d->feedback_smooth));
    d->feedback_smooth = fb_smooth;
    d->wet_smooth += 0.015f * (d->wet_target - d->wet_smooth);

    /* Effective feedback with Throw +0.18 boost, safely bounded */
    const float purge_gain = d->purge_gain;
    float eff_fb = fb_smooth + (0.18f * throw_env);
    if (eff_fb > 0.96f) {
        eff_fb = 0.96f;
    }
    eff_fb *= purge_gain;

    /* Combine normal send + Throw 100% send boost */
    const float send_l = in_l + (throw_l * throw_env);
    const float send_r = in_r + (throw_r * throw_env);
    const float send_mono = 0.5f * (send_l + send_r);

    d->wow_phase += d->wow_phase_inc;

    /* 1. Read, 1-pole darken, and soft-clip saturate all 4 tape lines */
    float tap_out[SP1_DUB_DELAY_LINES];
    float fb_sig[SP1_DUB_DELAY_LINES];
    const float drive_gain = 1.0f + (1.15f * d->drive_res_norm);
    const float inv_drive_comp = 1.0f - (0.22f * d->drive_res_norm);
    const float lp_coeff = d->lp_coeff;
    const bool rev = d->reverse_active;
    const float max_tap_wow = SP1_DUB_DELAY_MAX_TAP_SAMPLES + SP1_DUB_DELAY_WOW_MAX_SAMPLES;

    for (uint32_t i = 0U; i < SP1_DUB_DELAY_LINES; ++i) {
        const float wow = wow_blk[i];
        float raw;
        if (d->line_frozen[i] == 0U && !rev && d->xfade_rem[i] == 0U) {
            /* Fast inline forward tape read (99% of ticks) */
            float ts = d->tap_smooth[i] + (0.008f * (d->tap_target[i] - d->tap_smooth[i]));
            d->tap_smooth[i] = ts;
            const float offset = clampf_dub(ts + wow, 4.0f, max_tap_wow);
            const float abs_pos = wrap_line_pos((float)d->write_pos[i] - offset);
            d->last_read_abs[i] = abs_pos;
            raw = read_line_interp(d->buf[i], abs_pos) * purge_gain;
        } else {
            raw = read_delay_line_6k_special(d, i, wow) * purge_gain;
        }

        /* 1-pole darkening LPF + gentle ~85 Hz HPF/DC blocker inside each line's feedback path */
        float lp = d->lp_state[i] + (lp_coeff * (raw - d->lp_state[i]));
        float hp_z = d->hp_state[i] + (0.085f * (lp - d->hp_state[i]));
#if !defined(__ARM_FP) || (__ARM_FP == 0)
        if (fabsf(lp) < SP1_DSP_DENORMAL_FLOOR) {
            lp = 0.0f;
        }
        if (fabsf(hp_z) < SP1_DSP_DENORMAL_FLOOR) {
            hp_z = 0.0f;
        }
#endif
        d->lp_state[i] = lp;
        d->hp_state[i] = hp_z;
        const float shaped = lp - hp_z;

        /* Soft-clip tape saturation inside feedback path */
        const float sat = sp1_soft_clip(shaped * drive_gain) * inv_drive_comp;
        tap_out[i] = sat;
        fb_sig[i] = sat * eff_fb;

        const float a = fabsf(sat);
        if (a > peak_line[i]) {
            peak_line[i] = a;
        }
    }

    /* 2. Apply 5 cross-routing topologies to compute next write inputs */
    float write_in[SP1_DUB_DELAY_LINES];
    switch ((sp1_dub_route_t)d->route) {
        case SP1_DUB_ROUTE_CHAIN:
            /* A -> B -> C -> D -> A */
            write_in[0] = send_mono + fb_sig[3];
            write_in[1] = (tap_out[0] * 0.85f) + (fb_sig[1] * 0.15f);
            write_in[2] = (tap_out[1] * 0.85f) + (fb_sig[2] * 0.15f);
            write_in[3] = (tap_out[2] * 0.85f) + (fb_sig[3] * 0.15f);
            break;

        case SP1_DUB_ROUTE_STEREO_PARALLEL:
            /* A/C left, B/D right, gentle cross-feedback */
            write_in[0] = send_l + (fb_sig[0] * 0.85f) + (fb_sig[1] * 0.15f);
            write_in[1] = send_r + (fb_sig[1] * 0.85f) + (fb_sig[0] * 0.15f);
            write_in[2] = send_l + (fb_sig[2] * 0.85f) + (fb_sig[3] * 0.15f);
            write_in[3] = send_r + (fb_sig[3] * 0.85f) + (fb_sig[2] * 0.15f);
            break;

        case SP1_DUB_ROUTE_PING_PONG:
            /* A <-> B (tight rhythm) + C <-> D (cavern wash) */
            write_in[0] = send_l + fb_sig[1];
            write_in[1] = (send_r * 0.25f) + fb_sig[0];
            write_in[2] = send_l + fb_sig[3];
            write_in[3] = (send_r * 0.25f) + fb_sig[2];
            break;

        case SP1_DUB_ROUTE_MATRIX:
            /* Each line feeds next neighbor (0.7) + opposite line (0.3) */
            write_in[0] = send_l + (fb_sig[3] * 0.70f) + (fb_sig[2] * 0.30f);
            write_in[1] = send_r + (fb_sig[0] * 0.70f) + (fb_sig[3] * 0.30f);
            write_in[2] = send_l + (fb_sig[1] * 0.70f) + (fb_sig[0] * 0.30f);
            write_in[3] = send_r + (fb_sig[2] * 0.70f) + (fb_sig[1] * 0.30f);
            break;

        case SP1_DUB_ROUTE_ISOLATED:
        default:
            /* 4 independent stereo-panned taps, zero cross-bleed */
            write_in[0] = send_l + fb_sig[0];
            write_in[1] = send_r + fb_sig[1];
            write_in[2] = send_l + fb_sig[2];
            write_in[3] = send_r + fb_sig[3];
            break;
    }

    /* 3. Write back to non-frozen lines with soft-clip safety */
    for (uint32_t i = 0U; i < SP1_DUB_DELAY_LINES; ++i) {
        if (d->line_frozen[i] == 0U) {
            const float clipped = sp1_soft_clip(write_in[i] * purge_gain);
            uint32_t wp = d->write_pos[i];
            d->buf[i][wp] = clipped_to_i16(clipped);
            wp++;
            if (wp >= SP1_DUB_DELAY_LINE_LEN) {
                wp = 0U;
            }
            d->write_pos[i] = wp;
        }
    }

    /* 4. Sum 4 lines into stereo wet bus and apply stereo 6 kHz resonant TPT SVF */
    float wl;
    float wr;
    if ((sp1_dub_route_t)d->route == SP1_DUB_ROUTE_STEREO_PARALLEL ||
        (sp1_dub_route_t)d->route == SP1_DUB_ROUTE_PING_PONG) {
        wl = 0.55f * (tap_out[0] + tap_out[2]);
        wr = 0.55f * (tap_out[1] + tap_out[3]);
    } else {
        wl = (0.50f * tap_out[0]) + (0.20f * tap_out[1]) +
             (0.55f * tap_out[2]) + (0.12f * tap_out[3]);
        wr = (0.20f * tap_out[0]) + (0.50f * tap_out[1]) +
             (0.12f * tap_out[2]) + (0.55f * tap_out[3]);
    }

    const float svf_mix = 0.25f + (0.55f * d->drive_res_norm);
    const float dry_mix = 1.0f - svf_mix;

    sp1_svf_t *svf_l = &d->color_svf[0];
    const float lv3 = wl - svf_l->ic2eq;
    const float lv1 = (svf_l->a1 * svf_l->ic1eq) + (svf_l->a2 * lv3);
    const float lv2 = svf_l->ic2eq + (svf_l->a2 * svf_l->ic1eq) + (svf_l->a3 * lv3);
    svf_l->ic1eq = (2.0f * lv1) - svf_l->ic1eq;
    svf_l->ic2eq = (2.0f * lv2) - svf_l->ic2eq;

    sp1_svf_t *svf_r = &d->color_svf[1];
    const float rv3 = wr - svf_r->ic2eq;
    const float rv1 = (svf_r->a1 * svf_r->ic1eq) + (svf_r->a2 * rv3);
    const float rv2 = svf_r->ic2eq + (svf_r->a2 * svf_r->ic1eq) + (svf_r->a3 * rv3);
    svf_r->ic1eq = (2.0f * rv1) - svf_r->ic1eq;
    svf_r->ic2eq = (2.0f * rv2) - svf_r->ic2eq;

#if !defined(__ARM_FP) || (__ARM_FP == 0)
    if (fabsf(svf_l->ic1eq) < SP1_DSP_DENORMAL_FLOOR) { svf_l->ic1eq = 0.0f; }
    if (fabsf(svf_l->ic2eq) < SP1_DSP_DENORMAL_FLOOR) { svf_l->ic2eq = 0.0f; }
    if (fabsf(svf_r->ic1eq) < SP1_DSP_DENORMAL_FLOOR) { svf_r->ic1eq = 0.0f; }
    if (fabsf(svf_r->ic2eq) < SP1_DSP_DENORMAL_FLOOR) { svf_r->ic2eq = 0.0f; }
#endif

    *out_wet_l = sp1_soft_clip((wl * dry_mix) + ((lv2 + (0.25f * lv1)) * svf_mix));
    *out_wet_r = sp1_soft_clip((wr * dry_mix) + ((rv2 + (0.25f * rv1)) * svf_mix));
}

static inline void update_block_energy(sp1_dub_delay_t *d,
                                       const float peak_line[SP1_DUB_DELAY_LINES]) {
    for (uint32_t i = 0U; i < SP1_DUB_DELAY_LINES; ++i) {
        const float abs_e = peak_line[i] * 1.45f;
        const float target_e = (abs_e > 1.0f) ? 1.0f : abs_e;
        float e = d->energy[i];
        if (target_e > e) {
            e += 0.45f * (target_e - e);
        } else {
            e *= 0.985f; /* ~450 ms smooth wearing-groove fade @ 600 Hz block rate */
            if (e < 1.0e-4f) {
                e = 0.0f;
            }
        }
        d->energy[i] = e;
    }
}

/* Tight register-resident 48 kHz loop for real-time hardware PCM path (fits in 2 KB ICACHE) */
static SP1_DUB_DELAY_NOINLINE void process_block_fast_pcm(sp1_dub_delay_t *d,
                                                          const float wow_blk[SP1_DUB_DELAY_LINES],
                                                          float peak_line[SP1_DUB_DELAY_LINES],
                                                          const float *in_dry_l,
                                                          const float *in_dry_r,
                                                          const float *in_send_l,
                                                          const float *in_send_r,
                                                          const float *in_throw_l,
                                                          const float *in_throw_r,
                                                          const float *in_duck_env,
                                                          int16_t *out_interleaved_pcm,
                                                          uint32_t num_frames) {
    /* Hardware path: num_frames == 80 (multiple of 8) and decim_cnt == 0.
     * Process 8 frames per outer tick -> zero decim branch and zero send/throw accum in inner loop. */
    if (d->decim_cnt == 0U && (num_frames & 7U) == 0U) {
        float prev_l = d->prev_wet_l;
        float curr_l = d->curr_wet_l;
        float prev_r = d->prev_wet_r;
        float curr_r = d->curr_wet_r;
        const float duck_depth = d->duck_depth;
        const bool need_throw = d->throw_active || (d->throw_env > 0.0f);

        for (uint32_t base = 0U; base < num_frames; base += 8U) {
            const float step_l = (curr_l - prev_l) * SP1_DUB_DELAY_INV_DECIM;
            const float step_r = (curr_r - prev_r) * SP1_DUB_DELAY_INV_DECIM;
            float wet_l = prev_l;
            float wet_r = prev_r;
            const float wet_gain_base = d->wet_smooth * d->purge_gain;

            /* Full 8-sample boxcar anti-aliasing pre-average (exact parity with float path) */
            float sum_in_l = 0.0f;
            float sum_in_r = 0.0f;
            float sum_thr_l = 0.0f;
            float sum_thr_r = 0.0f;

            for (uint32_t k = 0U; k < 8U; ++k) {
                const uint32_t n = base + k;
                sum_in_l += in_send_l[n];
                sum_in_r += in_send_r[n];
                if (need_throw) {
                    sum_thr_l += in_throw_l[n];
                    sum_thr_r += in_throw_r[n];
                }
                const float wet_gain = wet_gain_base * (1.0f - (duck_depth * in_duck_env[n]));
                const float mix_l = sp1_soft_clip(in_dry_l[n] + (wet_l * wet_gain));
                const float mix_r = sp1_soft_clip(in_dry_r[n] + (wet_r * wet_gain));
                out_interleaved_pcm[n << 1U] = clipped_to_i16(mix_l);
                out_interleaved_pcm[(n << 1U) + 1U] = clipped_to_i16(mix_r);
                wet_l += step_l;
                wet_r += step_r;
            }

            prev_l = curr_l;
            prev_r = curr_r;
            process_matrix_tick_6k(d, wow_blk, peak_line,
                                   sum_in_l * SP1_DUB_DELAY_INV_DECIM,
                                   sum_in_r * SP1_DUB_DELAY_INV_DECIM,
                                   sum_thr_l * SP1_DUB_DELAY_INV_DECIM,
                                   sum_thr_r * SP1_DUB_DELAY_INV_DECIM,
                                   &curr_l, &curr_r);
        }

        d->prev_wet_l = prev_l;
        d->curr_wet_l = curr_l;
        d->prev_wet_r = prev_r;
        d->curr_wet_r = curr_r;
        return;
    }

    uint8_t decim_cnt = d->decim_cnt;
    float accum_in_l = d->accum_in_l;
    float accum_in_r = d->accum_in_r;
    float accum_thr_l = d->accum_throw_l;
    float accum_thr_r = d->accum_throw_r;
    float prev_l = d->prev_wet_l;
    float curr_l = d->curr_wet_l;
    float prev_r = d->prev_wet_r;
    float curr_r = d->curr_wet_r;
    float step_l = (curr_l - prev_l) * SP1_DUB_DELAY_INV_DECIM;
    float step_r = (curr_r - prev_r) * SP1_DUB_DELAY_INV_DECIM;
    float wet_l = prev_l + (step_l * (float)decim_cnt);
    float wet_r = prev_r + (step_r * (float)decim_cnt);
    float wet_gain_base = d->wet_smooth * d->purge_gain;
    const float duck_depth = d->duck_depth;

    for (uint32_t n = 0U; n < num_frames; ++n) {
        const float wl = wet_l;
        const float wr = wet_r;
        wet_l += step_l;
        wet_r += step_r;

        accum_in_l += in_send_l[n];
        accum_in_r += in_send_r[n];
        accum_thr_l += in_throw_l[n];
        accum_thr_r += in_throw_r[n];

        decim_cnt++;
        if (decim_cnt >= SP1_DUB_DELAY_DECIM_FACTOR) {
            decim_cnt = 0U;
            prev_l = curr_l;
            prev_r = curr_r;
            process_matrix_tick_6k(d, wow_blk, peak_line,
                                   accum_in_l * SP1_DUB_DELAY_INV_DECIM,
                                   accum_in_r * SP1_DUB_DELAY_INV_DECIM,
                                   accum_thr_l * SP1_DUB_DELAY_INV_DECIM,
                                   accum_thr_r * SP1_DUB_DELAY_INV_DECIM,
                                   &curr_l, &curr_r);
            accum_in_l = 0.0f;
            accum_in_r = 0.0f;
            accum_thr_l = 0.0f;
            accum_thr_r = 0.0f;
            step_l = (curr_l - prev_l) * SP1_DUB_DELAY_INV_DECIM;
            step_r = (curr_r - prev_r) * SP1_DUB_DELAY_INV_DECIM;
            wet_l = prev_l;
            wet_r = prev_r;
            wet_gain_base = d->wet_smooth * d->purge_gain;
        }

        const float wet_gain = wet_gain_base * (1.0f - (duck_depth * in_duck_env[n]));
        const float mix_l = sp1_soft_clip(in_dry_l[n] + (wl * wet_gain));
        const float mix_r = sp1_soft_clip(in_dry_r[n] + (wr * wet_gain));
        out_interleaved_pcm[n << 1U] = clipped_to_i16(mix_l);
        out_interleaved_pcm[(n << 1U) + 1U] = clipped_to_i16(mix_r);
    }

    d->decim_cnt = decim_cnt;
    d->accum_in_l = accum_in_l;
    d->accum_in_r = accum_in_r;
    d->accum_throw_l = accum_thr_l;
    d->accum_throw_r = accum_thr_r;
    d->prev_wet_l = prev_l;
    d->curr_wet_l = curr_l;
    d->prev_wet_r = prev_r;
    d->curr_wet_r = curr_r;
}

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
                                 uint32_t num_frames) {
    if (d == NULL || num_frames == 0U) {
        return;
    }

    if (d->svf_dirty) {
        refresh_filter_coeffs(d);
    }
    update_target_taps(d, step_16th_frames);

    /* Evaluate slow tape wow LFO (0.3..1.2 Hz) once per block (~600 Hz) */
    float wow_blk[SP1_DUB_DELAY_LINES];
    const float wow_amp = SP1_DUB_DELAY_WOW_MAX_SAMPLES * d->wow_depth;
    for (uint32_t i = 0U; i < SP1_DUB_DELAY_LINES; ++i) {
        wow_blk[i] = wow_amp * sp1_sine_lut(d->wow_phase + k_wow_phase_offset[i]);
    }
    float peak_line[SP1_DUB_DELAY_LINES] = { 0.0f, 0.0f, 0.0f, 0.0f };

    /* Fast real-time hardware path: PCM-only output, non-NULL inputs, no active Purge fade */
    if (d->purge_frames_rem == 0U &&
        out_l == NULL && out_r == NULL && out_interleaved_pcm != NULL &&
        in_dry_l != NULL && in_dry_r != NULL &&
        in_send_l != NULL && in_send_r != NULL &&
        in_throw_l != NULL && in_throw_r != NULL &&
        in_duck_env != NULL) {
        process_block_fast_pcm(d, wow_blk, peak_line,
                               in_dry_l, in_dry_r, in_send_l, in_send_r,
                               in_throw_l, in_throw_r, in_duck_env,
                               out_interleaved_pcm, num_frames);
        if (!d->purge_clearing) {
            update_block_energy(d, peak_line);
        }
        return;
    }

    for (uint32_t n = 0U; n < num_frames; ++n) {
        /* Handle clickless 40 ms Purge fade, then amortized 8 ms buffer clear */
        if (d->purge_frames_rem > 0U) {
            d->purge_frames_rem--;
            d->purge_gain = (float)d->purge_frames_rem * SP1_DUB_DELAY_INV_PURGE_FRAMES;
            if (d->purge_frames_rem == 0U) {
                for (uint32_t i = 0U; i < SP1_DUB_DELAY_LINES; ++i) {
                    d->lp_state[i] = 0.0f;
                    d->hp_state[i] = 0.0f;
                    d->energy[i] = 0.0f;
                }
                sp1_svf_reset(&d->color_svf[0]);
                sp1_svf_reset(&d->color_svf[1]);
                d->accum_in_l = 0.0f;
                d->accum_in_r = 0.0f;
                d->accum_throw_l = 0.0f;
                d->accum_throw_r = 0.0f;
                d->prev_wet_l = 0.0f;
                d->curr_wet_l = 0.0f;
                d->prev_wet_r = 0.0f;
                d->curr_wet_r = 0.0f;
                d->purge_clearing = true;
                d->purge_clear_idx = 0U;
                d->purge_gain = 0.0f;
            }
        }

        const float dry_l = (in_dry_l != NULL) ? in_dry_l[n] : 0.0f;
        const float dry_r = (in_dry_r != NULL) ? in_dry_r[n] : 0.0f;
        const float send_l = (in_send_l != NULL) ? in_send_l[n] : 0.0f;
        const float send_r = (in_send_r != NULL) ? in_send_r[n] : 0.0f;
        const float thr_l = (in_throw_l != NULL) ? in_throw_l[n] : send_l;
        const float thr_r = (in_throw_r != NULL) ? in_throw_r[n] : send_r;

        /* Linear 8x upsampling from 6 kHz to 48 kHz */
        const float interp = (float)d->decim_cnt * SP1_DUB_DELAY_INV_DECIM;
        const float wet_l = d->prev_wet_l + ((d->curr_wet_l - d->prev_wet_l) * interp);
        const float wet_r = d->prev_wet_r + ((d->curr_wet_r - d->prev_wet_r) * interp);

        /* Boxcar 8x decimation accumulator (anti-aliasing pre-average) */
        d->accum_in_l += send_l;
        d->accum_in_r += send_r;
        d->accum_throw_l += thr_l;
        d->accum_throw_r += thr_r;

        d->decim_cnt++;
        if (d->decim_cnt >= SP1_DUB_DELAY_DECIM_FACTOR) {
            d->decim_cnt = 0U;
            d->prev_wet_l = d->curr_wet_l;
            d->prev_wet_r = d->curr_wet_r;

            const float avg_in_l = d->accum_in_l * SP1_DUB_DELAY_INV_DECIM;
            const float avg_in_r = d->accum_in_r * SP1_DUB_DELAY_INV_DECIM;
            const float avg_thr_l = d->accum_throw_l * SP1_DUB_DELAY_INV_DECIM;
            const float avg_thr_r = d->accum_throw_r * SP1_DUB_DELAY_INV_DECIM;
            d->accum_in_l = 0.0f;
            d->accum_in_r = 0.0f;
            d->accum_throw_l = 0.0f;
            d->accum_throw_r = 0.0f;

            process_matrix_tick_6k(d, wow_blk, peak_line,
                                   avg_in_l, avg_in_r,
                                   avg_thr_l, avg_thr_r,
                                   &d->curr_wet_l, &d->curr_wet_r);
        }

        /* Optional side-chain ducking on wet return */
        float wet_gain = d->wet_smooth * d->purge_gain;
        if (in_duck_env != NULL) {
            const float duck = clampf_dub(in_duck_env[n], 0.0f, 1.0f);
            wet_gain *= (1.0f - (d->duck_depth * duck));
        }

        const float mix_l = sp1_soft_clip(dry_l + (wet_l * wet_gain));
        const float mix_r = sp1_soft_clip(dry_r + (wet_r * wet_gain));

        if (out_l != NULL) {
            out_l[n] = mix_l;
        }
        if (out_r != NULL) {
            out_r[n] = mix_r;
        }
        if (out_interleaved_pcm != NULL) {
            out_interleaved_pcm[n * 2U] = float_to_i16_sat(mix_l);
            out_interleaved_pcm[(n * 2U) + 1U] = float_to_i16_sat(mix_r);
        }
    }

    if (!d->purge_clearing && d->purge_frames_rem == 0U) {
        update_block_energy(d, peak_line);
    }
}
