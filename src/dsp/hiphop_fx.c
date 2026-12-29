#include "dsp/hiphop_fx.h"

#include <math.h>
#include <string.h>

#define SP1_HH_INV_32768        0.000030517578125f
#define SP1_HH_INV_6            0.16666667f
#define SP1_HH_ECHO_MAX_DELAY   4080.0f
#define SP1_HH_ECHO_MIN_DELAY   8.0f
#define SP1_HH_WOW_INC          49213U    /* ~0.55 Hz @ 48 kHz (0.55 * 2^32 / 48000) */
#define SP1_HH_FLUTTER_INC      456340U   /* ~5.10 Hz @ 48 kHz */

static inline float hh_clampf(float x, float lo, float hi) {
    if (x < lo) {
        return lo;
    }
    if (x > hi) {
        return hi;
    }
    return x;
}

static inline int16_t hh_float_to_i16(float x) {
    const float clamped = hh_clampf(x, -1.0f, 1.0f);
    const float scaled = clamped * 32767.0f;
    return (int16_t)((scaled >= 0.0f) ? (scaled + 0.5f) : (scaled - 0.5f));
}

static inline float hh_read_echo_interp(const int16_t *buf, uint32_t write_pos, float delay_samples) {
    const float d = hh_clampf(delay_samples, SP1_HH_ECHO_MIN_DELAY, SP1_HH_ECHO_MAX_DELAY);
    const uint32_t d_int = (uint32_t)d;
    const float frac = d - (float)d_int;
    const uint32_t idx0 = (write_pos - d_int) & SP1_HH_ECHO_TAP_MASK;
    const uint32_t idx1 = (idx0 - 1U) & SP1_HH_ECHO_TAP_MASK;
    const float s0 = (float)buf[idx0] * SP1_HH_INV_32768;
    const float s1 = (float)buf[idx1] * SP1_HH_INV_32768;
    return s0 + (s1 - s0) * frac;
}

/* Read stereo frame from 24 kHz ring buffer at fractional index `pos` (wrapped modulo 8192). */
static inline void hh_read_vinyl_interp(const int16_t *buf,
                                        float pos,
                                        float *out_l,
                                        float *out_r) {
    /* Wrap pos safely into [0, SP1_HH_VINYL_FRAMES) without fmodf division */
    float wrapped = pos;
    while (wrapped < 0.0f) {
        wrapped += (float)SP1_HH_VINYL_FRAMES;
    }
    while (wrapped >= (float)SP1_HH_VINYL_FRAMES) {
        wrapped -= (float)SP1_HH_VINYL_FRAMES;
    }
    const uint32_t i0 = ((uint32_t)wrapped) & SP1_HH_VINYL_MASK;
    const uint32_t i1 = (i0 + 1U) & SP1_HH_VINYL_MASK;
    const float frac = wrapped - (float)i0;

    const float l0 = (float)buf[i0 * 2U] * SP1_HH_INV_32768;
    const float r0 = (float)buf[i0 * 2U + 1U] * SP1_HH_INV_32768;
    const float l1 = (float)buf[i1 * 2U] * SP1_HH_INV_32768;
    const float r1 = (float)buf[i1 * 2U + 1U] * SP1_HH_INV_32768;

    *out_l = l0 + (l1 - l0) * frac;
    *out_r = r0 + (r1 - r0) * frac;
}

static inline bool hh_fx_iso_in_bypass(float iso) {
    return (iso >= SP1_HH_ISO_DEADZONE_LOW && iso <= SP1_HH_ISO_DEADZONE_HIGH);
}

static void hh_fx_update_isolator(sp1_hh_fx_t *fx) {
    const float iso = fx->isolator;
    if (hh_fx_iso_in_bypass(iso)) {
        sp1_svf_reset(&fx->iso_svf_l);
        sp1_svf_reset(&fx->iso_svf_r);
        fx->isolator_last = iso;
        return;
    }

    float cutoff_hz = 1000.0f;
    float q = 0.85f;
    if (iso < SP1_HH_ISO_DEADZONE_LOW) {
        /* 0.0 -> 180 Hz, 0.45 -> 16000 Hz exponential sweep */
        const float norm = hh_clampf(iso * 2.2222222f, 0.0f, 1.0f);
        cutoff_hz = 180.0f * powf(88.88889f, norm);
        q = 0.85f + (1.0f - norm) * 1.15f;
    } else {
        /* 0.55 -> 45 Hz, 1.0 -> 6200 Hz exponential sweep */
        const float norm = hh_clampf((iso - SP1_HH_ISO_DEADZONE_HIGH) * 2.2222222f, 0.0f, 1.0f);
        cutoff_hz = 45.0f * powf(137.77778f, norm);
        q = 0.85f + norm * 1.15f;
    }
    sp1_svf_set_params(&fx->iso_svf_l, cutoff_hz, q);
    fx->iso_svf_r.a1 = fx->iso_svf_l.a1;
    fx->iso_svf_r.a2 = fx->iso_svf_l.a2;
    fx->iso_svf_r.a3 = fx->iso_svf_l.a3;
    fx->iso_svf_r.k = fx->iso_svf_l.k;
    fx->isolator_last = iso;
}

static void hh_fx_update_crusher(sp1_hh_fx_t *fx) {
    const float g = fx->grit;
    if (g < 0.02f) {
        fx->crush_hold_samples = 1U;
        fx->crush_q_scale = 0.0f;
        fx->crush_q_inv = 0.0f;
        return;
    }
    /* Hold factor 1..8 (48 kHz -> 6 kHz warm SP-1200 crunch) */
    uint32_t hold = 1U + (uint32_t)(g * 7.0f + 0.5f);
    if (hold > 8U) {
        hold = 8U;
    }
    fx->crush_hold_samples = hold;

    /* Continuous quantization levels: ~4096 (12-bit) down to ~48 (6-bit) */
    const float bits = 13.0f - (g * 7.0f); /* 13-bit down to 6-bit */
    const float steps = powf(2.0f, bits - 1.0f);
    fx->crush_q_scale = steps;
    fx->crush_q_inv = 1.0f / steps;
}

static float hh_echo_div_multiplier(sp1_hh_echo_div_t div) {
    switch (div) {
        case SP1_HH_ECHO_DIV_1_16:     return 1.0f;
        case SP1_HH_ECHO_DIV_DOT_1_16: return 1.5f;
        case SP1_HH_ECHO_DIV_1_8:      return 2.0f;
        case SP1_HH_ECHO_DIV_DOT_1_8:  return 3.0f;
        case SP1_HH_ECHO_DIV_1_4:      return 4.0f;
        default:                       return 2.0f;
    }
}

void sp1_hh_fx_init(sp1_hh_fx_t *fx) {
    if (fx == NULL) {
        return;
    }
    memset(fx, 0, sizeof(*fx));

    fx->brake_speed_param = 0.50f;
    fx->brake_rate = 1.0f;
    fx->brake_gain = 1.0f;

    fx->djfx_div = SP1_HH_DJFX_DIV_1_16;
    fx->djfx_pitch = 0.92f;
    fx->djfx_loop_len = 2400U;

    fx->wow_flutter = 0.28f;

    fx->echo_div = SP1_HH_ECHO_DIV_1_8;
    fx->echo_feedback = 0.42f;
    fx->echo_wet = 0.24f;
    fx->echo_read_delay = 2000.0f;
    fx->echo_target_delay = 2000.0f;

    fx->vinyl_comp = 0.35f;
    fx->grit = 0.14f;
    fx->crackle_level = 0.22f;
    fx->rng_state = 0x51A7F3C9U;

    fx->isolator = 0.50f;
    fx->isolator_last = 0.50f;
    sp1_svf_reset(&fx->iso_svf_l);
    sp1_svf_reset(&fx->iso_svf_r);
    /* Populate valid non-zero SVF coefficients so the filter can never run zeroed */
    sp1_svf_set_params(&fx->iso_svf_l, 16000.0f, 0.85f);
    fx->iso_svf_r.a1 = fx->iso_svf_l.a1;
    fx->iso_svf_r.a2 = fx->iso_svf_l.a2;
    fx->iso_svf_r.a3 = fx->iso_svf_l.a3;
    fx->iso_svf_r.k = fx->iso_svf_l.k;
    hh_fx_update_crusher(fx);
}

void sp1_hh_fx_reset_buffers(sp1_hh_fx_t *fx) {
    if (fx == NULL) {
        return;
    }
    memset(fx->vinyl_buf, 0, sizeof(fx->vinyl_buf));
    memset(fx->echo_l, 0, sizeof(fx->echo_l));
    memset(fx->echo_r, 0, sizeof(fx->echo_r));
    fx->vinyl_write_pos = 0U;
    fx->vinyl_decim_cnt = 0U;
    fx->vinyl_accum_l = 0.0f;
    fx->vinyl_accum_r = 0.0f;
    fx->echo_write_pos = 0U;
    fx->echo_decim_cnt = 0U;
    fx->echo_in_l = 0.0f;
    fx->echo_in_r = 0.0f;
    fx->echo_prev_l = 0.0f;
    fx->echo_prev_r = 0.0f;
    fx->echo_curr_l = 0.0f;
    fx->echo_curr_r = 0.0f;
    fx->echo_lp_l = 0.0f;
    fx->echo_lp_r = 0.0f;
    fx->brake_rate = 1.0f;
    fx->brake_lag = 0.0f;
    fx->brake_gain = 1.0f;
    fx->brake_release_mix = 0.0f;
    fx->djfx_release_mix = 0.0f;
    sp1_svf_reset(&fx->iso_svf_l);
    sp1_svf_reset(&fx->iso_svf_r);
}

void sp1_hh_fx_set_main_params(sp1_hh_fx_t *fx,
                               float vinyl_comp,
                               float isolator,
                               float grit,
                               float echo_wet) {
    if (fx == NULL) {
        return;
    }
    fx->vinyl_comp = hh_clampf(vinyl_comp, 0.0f, 1.0f);
    fx->isolator = hh_clampf(isolator, 0.0f, 1.0f);
    fx->grit = hh_clampf(grit, 0.0f, 1.0f);
    fx->echo_wet = hh_clampf(echo_wet, 0.0f, 1.0f);

    const bool was_bypass = hh_fx_iso_in_bypass(fx->isolator_last);
    const bool now_bypass = hh_fx_iso_in_bypass(fx->isolator);
    if (was_bypass != now_bypass || fabsf(fx->isolator - fx->isolator_last) > 0.002f) {
        hh_fx_update_isolator(fx);
    }
    hh_fx_update_crusher(fx);
}

void sp1_hh_fx_set_tape_params(sp1_hh_fx_t *fx,
                               float wow_flutter,
                               float crackle_level,
                               float echo_feedback,
                               float brake_speed) {
    if (fx == NULL) {
        return;
    }
    fx->wow_flutter = hh_clampf(wow_flutter, 0.0f, 1.0f);
    fx->crackle_level = hh_clampf(crackle_level, 0.0f, 1.0f);
    fx->echo_feedback = hh_clampf(echo_feedback, 0.0f, 0.90f);
    fx->brake_speed_param = hh_clampf(brake_speed, 0.0f, 1.0f);
}

void sp1_hh_fx_set_echo_div(sp1_hh_fx_t *fx, sp1_hh_echo_div_t div) {
    if (fx == NULL) {
        return;
    }
    if (div >= SP1_HH_ECHO_DIV_COUNT) {
        div = SP1_HH_ECHO_DIV_1_8;
    }
    fx->echo_div = div;
}

void sp1_hh_fx_set_live_mfx(sp1_hh_fx_t *fx,
                            bool brake_active,
                            bool djfx_active,
                            sp1_hh_djfx_div_t djfx_div,
                            float djfx_pitch,
                            bool echo_throw) {
    if (fx == NULL) {
        return;
    }
    fx->brake_active = brake_active;
    fx->djfx_active = djfx_active && !brake_active; /* Brake has priority if both held */
    if (djfx_div < SP1_HH_DJFX_DIV_COUNT) {
        fx->djfx_div = djfx_div;
    }
    fx->djfx_pitch = hh_clampf(djfx_pitch, 0.50f, 1.0f);
    fx->echo_throw = echo_throw;
}

float sp1_hh_fx_get_pump_meter(const sp1_hh_fx_t *fx) {
    return (fx != NULL) ? fx->pump_meter : 0.0f;
}

float sp1_hh_fx_get_brake_rate(const sp1_hh_fx_t *fx) {
    return (fx != NULL) ? fx->brake_rate : 1.0f;
}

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
                             uint32_t num_frames) {
    if (fx == NULL || dry_l == NULL || dry_r == NULL || num_frames == 0U) {
        return;
    }

    if (step_16th_frames < 1200U) {
        step_16th_frames = 1200U;
    }

    /* Update tempo-synced echo target delay at 8 kHz (step_16th_frames / 6) */
    const float base_8k = (float)step_16th_frames * SP1_HH_INV_6;
    fx->echo_target_delay = hh_clampf(base_8k * hh_echo_div_multiplier(fx->echo_div),
                                      SP1_HH_ECHO_MIN_DELAY,
                                      SP1_HH_ECHO_MAX_DELAY);

    /* Compute Vinyl Brake per-sample deceleration step (block-rate division only!) */
    /* Duration: 0.0 -> 0.18 s (fast stop), 1.0 -> 0.62 s (heavy platter stop) */
    const float brake_sec = 0.18f + fx->brake_speed_param * 0.44f;
    const float brake_dec_per_sample = SP1_DSP_INV_FS_HZ / brake_sec;

    /* Handle Vinyl Brake engage / release transitions */
    if (fx->brake_active && !fx->brake_was_active) {
        fx->brake_rate = 1.0f;
        fx->brake_lag = 2.0f;
        fx->brake_gain = 1.0f;
        fx->brake_release_mix = 0.0f;
    } else if (!fx->brake_active && fx->brake_was_active) {
        fx->brake_release_mix = 1.0f;
    }
    fx->brake_was_active = fx->brake_active;

    /* Handle DJFX Looper engage / release transitions */
    if (fx->djfx_active && !fx->djfx_was_active) {
        uint32_t div_shift = 1U; /* 1/16 default at 24 kHz = step_16th_frames / 2 */
        if (fx->djfx_div == SP1_HH_DJFX_DIV_1_8) {
            div_shift = 0U;      /* 2 * 16th / 2 = step_16th_frames */
        } else if (fx->djfx_div == SP1_HH_DJFX_DIV_1_32) {
            div_shift = 2U;      /* 0.5 * 16th / 2 = step_16th_frames / 4 */
        }
        uint32_t loop_24k = step_16th_frames >> div_shift;
        if (loop_24k < SP1_HH_VINYL_MIN_LOOP) {
            loop_24k = SP1_HH_VINYL_MIN_LOOP;
        }
        if (loop_24k > SP1_HH_VINYL_MAX_LOOP) {
            loop_24k = SP1_HH_VINYL_MAX_LOOP;
        }
        fx->djfx_loop_len = loop_24k;
        fx->djfx_loop_start = (fx->vinyl_write_pos - loop_24k) & SP1_HH_VINYL_MASK;
        fx->djfx_read_offset = 0.0f;
        fx->djfx_release_mix = 0.0f;
    } else if (!fx->djfx_active && fx->djfx_was_active) {
        fx->djfx_release_mix = 1.0f;
    }
    fx->djfx_was_active = fx->djfx_active;

    const bool iso_bypass = (fx->isolator >= SP1_HH_ISO_DEADZONE_LOW &&
                             fx->isolator <= SP1_HH_ISO_DEADZONE_HIGH);
    const bool iso_is_lp = (fx->isolator < SP1_HH_ISO_DEADZONE_LOW);
    const bool grit_active = (fx->grit >= 0.02f);
    const bool wow_active = (fx->wow_flutter >= 0.02f);
    const bool crackle_active = (fx->crackle_level >= 0.01f);

    const float comp_amt = fx->vinyl_comp;
    const float comp_makeup = 1.0f + comp_amt * 0.42f;
    const float eff_echo_wet = fx->echo_wet;
    const float echo_fb_base = fx->echo_feedback;
    const float crackle_amt = fx->crackle_level;
    const float wow_depth_24k = fx->wow_flutter * 56.0f; /* up to +/-2.3 ms @ 24 kHz */
    const float flutter_depth_24k = fx->wow_flutter * 10.0f;

    float pump_peak = 0.0f;

    for (uint32_t i = 0U; i < num_frames; ++i) {
        /* ── 1. Warm Lo-Fi Tape Echo (8 kHz ping-pong / slapback) ────────── */
        const float throw_target = fx->echo_throw ? 1.0f : 0.0f;
        fx->throw_env += (throw_target - fx->throw_env) * 0.015f;

        const float sl = (send_l != NULL) ? send_l[i] : 0.0f;
        const float sr = (send_r != NULL) ? send_r[i] : 0.0f;
        const float tl = (throw_l != NULL) ? throw_l[i] : 0.0f;
        const float tr = (throw_r != NULL) ? throw_r[i] : 0.0f;

        fx->echo_in_l += sl + (tl * fx->throw_env * 0.90f);
        fx->echo_in_r += sr + (tr * fx->throw_env * 0.90f);
        fx->echo_decim_cnt++;

        if (fx->echo_decim_cnt >= SP1_HH_ECHO_DECIM) {
            fx->echo_decim_cnt = 0U;
            const float avg_l = fx->echo_in_l * SP1_HH_INV_6;
            const float avg_r = fx->echo_in_r * SP1_HH_INV_6;
            fx->echo_in_l = 0.0f;
            fx->echo_in_r = 0.0f;

            /* Smooth Doppler tape delay glide */
            fx->echo_read_delay += (fx->echo_target_delay - fx->echo_read_delay) * 0.015f;

            const float tap_l = hh_read_echo_interp(fx->echo_l, fx->echo_write_pos, fx->echo_read_delay);
            const float tap_r = hh_read_echo_interp(fx->echo_r, fx->echo_write_pos, fx->echo_read_delay * 0.75f);

            /* 1-pole tape darkening LPF (~2.4 kHz @ 8 kHz clock) */
            fx->echo_lp_l += (tap_l - fx->echo_lp_l) * 0.58f;
            fx->echo_lp_r += (tap_r - fx->echo_lp_r) * 0.58f;
            if (fabsf(fx->echo_lp_l) < SP1_DSP_DENORMAL_FLOOR) { fx->echo_lp_l = 0.0f; }
            if (fabsf(fx->echo_lp_r) < SP1_DSP_DENORMAL_FLOOR) { fx->echo_lp_r = 0.0f; }

            const float fb = hh_clampf(echo_fb_base + fx->throw_env * 0.24f, 0.0f, 0.91f);
            /* Cross-coupled ping-pong write with tape soft clip */
            const float wr_l = sp1_soft_clip(avg_l + (fx->echo_lp_r * fb));
            const float wr_r = sp1_soft_clip(avg_r + (fx->echo_lp_l * fb));

            fx->echo_l[fx->echo_write_pos] = hh_float_to_i16(wr_l);
            fx->echo_r[fx->echo_write_pos] = hh_float_to_i16(wr_r);
            fx->echo_write_pos = (fx->echo_write_pos + 1U) & SP1_HH_ECHO_TAP_MASK;

            fx->echo_prev_l = fx->echo_curr_l;
            fx->echo_prev_r = fx->echo_curr_r;
            fx->echo_curr_l = fx->echo_lp_l;
            fx->echo_curr_r = fx->echo_lp_r;
        }

        const float echo_t = (float)fx->echo_decim_cnt * SP1_HH_INV_6;
        const float echo_out_l = fx->echo_prev_l + (fx->echo_curr_l - fx->echo_prev_l) * echo_t;
        const float echo_out_r = fx->echo_prev_r + (fx->echo_curr_r - fx->echo_prev_r) * echo_t;

        const float wet_gain = hh_clampf(eff_echo_wet + fx->throw_env * 0.35f, 0.0f, 1.0f);
        float l = dry_l[i] + echo_out_l * wet_gain;
        float r = dry_r[i] + echo_out_r * wet_gain;

        /* ── 2. SP-303 Vinyl Sim Compressor / Kick Pump ──────────────────── */
        const float abs_in = fmaxf(fabsf(l), fabsf(r));
        const float env_coeff = (abs_in > fx->comp_env) ? 0.06f : 0.00045f;
        fx->comp_env += (abs_in - fx->comp_env) * env_coeff;
        if (fx->comp_env < SP1_DSP_DENORMAL_FLOOR) {
            fx->comp_env = 0.0f;
        }

        const float kick_env = (kick_duck_env != NULL) ? kick_duck_env[i] : 0.0f;
        if (comp_amt > 0.01f) {
            const float bus_over = fmaxf(0.0f, fx->comp_env - 0.18f);
            const float bus_gr = bus_over * comp_amt * 1.15f;
            const float sc_gr = kick_env * comp_amt * 0.38f;
            const float gr = hh_clampf(1.0f - (bus_gr + sc_gr), 0.32f, 1.0f);
            l = sp1_soft_clip(l * gr * comp_makeup);
            r = sp1_soft_clip(r * gr * comp_makeup);
            const float p = hh_clampf((1.0f - gr) * 1.8f, 0.0f, 1.0f);
            if (p > pump_peak) {
                pump_peak = p;
            }
        } else if (kick_env > pump_peak) {
            pump_peak = kick_env * 0.5f;
        }

        /* ── 3. 12-Bit / SP-1200 Grit Crusher ────────────────────────────── */
        if (grit_active) {
            if (fx->crush_cnt == 0U) {
                const float ql = floorf(l * fx->crush_q_scale + 0.5f) * fx->crush_q_inv;
                const float qr = floorf(r * fx->crush_q_scale + 0.5f) * fx->crush_q_inv;
                fx->crush_held_l = ql;
                fx->crush_held_r = qr;
            }
            fx->crush_cnt++;
            if (fx->crush_cnt >= fx->crush_hold_samples) {
                fx->crush_cnt = 0U;
            }
            l = fx->crush_held_l;
            r = fx->crush_held_r;
        }

        /* ── 4. Warm DJ Isolator (Stereo Cytomic TPT SVF) ────────────────── */
        if (!iso_bypass) {
            float lp_l = 0.0f, bp_l = 0.0f, hp_l = 0.0f;
            float lp_r = 0.0f, bp_r = 0.0f, hp_r = 0.0f;
            sp1_svf_process(&fx->iso_svf_l, l, &lp_l, &bp_l, &hp_l);
            sp1_svf_process(&fx->iso_svf_r, r, &lp_r, &bp_r, &hp_r);
            l = iso_is_lp ? lp_l : hp_l;
            r = iso_is_lp ? lp_r : hp_r;
        }

        /* ── 5. 32 KB Stereo Vinyl Buffer: Brake / DJFX / Cassette Wow ───── */
        const float live_l = l;
        const float live_r = r;

        /* Record into 24 kHz stereo ring buffer unless DJFX has frozen it */
        if (!fx->djfx_active) {
            fx->vinyl_accum_l += live_l;
            fx->vinyl_accum_r += live_r;
            fx->vinyl_decim_cnt++;
            if (fx->vinyl_decim_cnt >= SP1_HH_VINYL_DECIM) {
                fx->vinyl_decim_cnt = 0U;
                const uint32_t w = fx->vinyl_write_pos;
                fx->vinyl_buf[w * 2U] = hh_float_to_i16(fx->vinyl_accum_l * 0.5f);
                fx->vinyl_buf[w * 2U + 1U] = hh_float_to_i16(fx->vinyl_accum_r * 0.5f);
                fx->vinyl_accum_l = 0.0f;
                fx->vinyl_accum_r = 0.0f;
                fx->vinyl_write_pos = (w + 1U) & SP1_HH_VINYL_MASK;
            }
        }

        if (fx->brake_active) {
            /* Decelerate smoothly from 1.0x -> 0.0x */
            if (fx->brake_rate > 0.0f) {
                fx->brake_rate -= brake_dec_per_sample;
                if (fx->brake_rate < 0.0f) {
                    fx->brake_rate = 0.0f;
                }
            }

            /* Lag behind live 24 kHz write head grows as 0.5 * (1 - rate) */
            fx->brake_lag += 0.5f * (1.0f - fx->brake_rate);
            if (fx->brake_lag > (float)(SP1_HH_VINYL_FRAMES - 128U)) {
                fx->brake_lag = (float)(SP1_HH_VINYL_FRAMES - 128U);
                fx->brake_rate = 0.0f;
            }

            if (fx->brake_rate <= 0.008f) {
                /* Fade smoothly to halted platter silence (~20 ms) */
                fx->brake_gain *= 0.9965f;
                if (fx->brake_gain < SP1_DSP_ENV_FLOOR) {
                    fx->brake_gain = 0.0f;
                }
            }

            const float cur_write = (float)fx->vinyl_write_pos + (float)fx->vinyl_decim_cnt * 0.5f;
            const float read_pos = cur_write - fx->brake_lag;
            float bl = 0.0f, br = 0.0f;
            hh_read_vinyl_interp(fx->vinyl_buf, read_pos, &bl, &br);
            l = bl * fx->brake_gain;
            r = br * fx->brake_gain;
            fx->brake_last_l = l;
            fx->brake_last_r = r;
        } else if (fx->djfx_active) {
            /* Loop captured slice at djfx_pitch [0.5x..1.0x] with boundary crossfade */
            const float len_f = (float)fx->djfx_loop_len;
            const float read_pos = (float)fx->djfx_loop_start + fx->djfx_read_offset;
            float dl = 0.0f, dr = 0.0f;
            hh_read_vinyl_interp(fx->vinyl_buf, read_pos, &dl, &dr);

            /* Smooth 32-frame (24 kHz) wraparound crossfade into pre-roll frames
             * (djfx_loop_start - remain -> arrives seamlessly at djfx_loop_start + 0 on wrap) */
            const float xfade_24k = 32.0f;
            const float remain = len_f - fx->djfx_read_offset;
            if (remain < xfade_24k && len_f > (xfade_24k * 2.0f)) {
                const float t = (xfade_24k - remain) * 0.03125f; /* 1 / 32 */
                float sl_pre = 0.0f, sr_pre = 0.0f;
                hh_read_vinyl_interp(fx->vinyl_buf,
                                     (float)fx->djfx_loop_start - remain,
                                     &sl_pre, &sr_pre);
                dl = dl + (sl_pre - dl) * t;
                dr = dr + (sr_pre - dr) * t;
            }

            fx->djfx_read_offset += 0.5f * fx->djfx_pitch;
            if (fx->djfx_read_offset >= len_f) {
                fx->djfx_read_offset -= len_f;
            }
            l = dl;
            r = dr;
            fx->djfx_last_l = l;
            fx->djfx_last_r = r;
        } else {
            /* Normal playback: optional Cassette Wow & Flutter */
            if (wow_active) {
                fx->wow_phase += SP1_HH_WOW_INC;
                fx->flutter_phase += SP1_HH_FLUTTER_INC;
                const float w_lfo = sp1_sine_lut(fx->wow_phase);
                const float f_lfo = sp1_sine_lut(fx->flutter_phase);
                const float delay_24k = 80.0f + w_lfo * wow_depth_24k + f_lfo * flutter_depth_24k;
                const float cur_write = (float)fx->vinyl_write_pos + (float)fx->vinyl_decim_cnt * 0.5f;
                hh_read_vinyl_interp(fx->vinyl_buf, cur_write - delay_24k, &l, &r);
            }

            /* Clickless 64-frame release crossfade from Brake or DJFX */
            if (fx->brake_release_mix > 0.0f) {
                l = l + (fx->brake_last_l - l) * fx->brake_release_mix;
                r = r + (fx->brake_last_r - r) * fx->brake_release_mix;
                fx->brake_release_mix -= SP1_HH_VINYL_INV_XFADE;
                if (fx->brake_release_mix < 0.0f) {
                    fx->brake_release_mix = 0.0f;
                }
                fx->brake_rate = 1.0f;
            } else if (fx->djfx_release_mix > 0.0f) {
                l = l + (fx->djfx_last_l - l) * fx->djfx_release_mix;
                r = r + (fx->djfx_last_r - r) * fx->djfx_release_mix;
                fx->djfx_release_mix -= SP1_HH_VINYL_INV_XFADE;
                if (fx->djfx_release_mix < 0.0f) {
                    fx->djfx_release_mix = 0.0f;
                }
            }
        }

        /* ── 6. Vinyl Crackle & Cassette Hiss (stays alive even when braked) */
        if (crackle_active) {
            const float n = sp1_xorshift32_noise(&fx->rng_state);
            /* Warm band-limited tape hiss */
            fx->hiss_lp_z += (n - fx->hiss_lp_z) * 0.22f;
            if (fabsf(fx->hiss_lp_z) < SP1_DSP_DENORMAL_FLOOR) { fx->hiss_lp_z = 0.0f; }
            const float hiss = fx->hiss_lp_z * (crackle_amt * 0.016f);

            /* Sparse vinyl dust impulses (triggered when rng top bits hit threshold) */
            float pop = 0.0f;
            if ((fx->rng_state & 0x7FFU) == 0U) {
                pop = n * (0.28f + crackle_amt * 0.35f);
            }
            fx->crackle_lp_z += (pop - fx->crackle_lp_z) * 0.45f;
            fx->crackle_hp_z += (fx->crackle_lp_z - fx->crackle_hp_z) * 0.10f;
            if (fabsf(fx->crackle_lp_z) < SP1_DSP_DENORMAL_FLOOR) { fx->crackle_lp_z = 0.0f; }
            if (fabsf(fx->crackle_hp_z) < SP1_DSP_DENORMAL_FLOOR) { fx->crackle_hp_z = 0.0f; }
            const float crackle = (fx->crackle_lp_z - fx->crackle_hp_z) * crackle_amt * 0.40f;

            l += hiss + crackle;
            r += hiss + (crackle * 0.85f);
        }

        /* ── 7. Division-Free Master Soft Clip & Output ──────────────────── */
        const float final_l = sp1_soft_clip(l);
        const float final_r = sp1_soft_clip(r);

        if (out_l != NULL) {
            out_l[i] = final_l;
        }
        if (out_r != NULL) {
            out_r[i] = final_r;
        }
        if (interleaved_pcm != NULL) {
            interleaved_pcm[i * 2U] = hh_float_to_i16(final_l);
            interleaved_pcm[i * 2U + 1U] = hh_float_to_i16(final_r);
        }
    }

    /* Smooth pump meter for LED HUD */
    fx->pump_meter += (pump_peak - fx->pump_meter) * 0.35f;
}
