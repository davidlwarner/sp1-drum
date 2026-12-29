#include "dsp/hiphop_fx.h"
#include "hal/hal_audio.h"
#include "test_harness.h"

#include <math.h>
#include <string.h>

static void fill_sine_block(float *l, float *r, uint32_t n, uint32_t *phase, float freq_hz, float amp) {
    const uint32_t inc = sp1_hz_to_phase_inc(freq_hz);
    for (uint32_t i = 0U; i < n; ++i) {
        const float s = sp1_sine_lut(*phase) * amp;
        l[i] = s;
        r[i] = s * 0.9f;
        *phase += inc;
    }
}

static void test_hiphop_fx_sram_budget(void) {
    printf("  [SRAM] sp1_hh_fx_t = %zu B\n", sizeof(sp1_hh_fx_t));
    TEST_ASSERT(sizeof(sp1_hh_fx_t) >= 49152U);
    TEST_ASSERT(sizeof(sp1_hh_fx_t) <= 51200U); /* <= 50 KB */
}

static void test_hiphop_fx_vinyl_brake_stop_and_release(void) {
    static sp1_hh_fx_t fx;
    sp1_hh_fx_init(&fx);
    sp1_hh_fx_set_main_params(&fx, 0.0f, 0.50f, 0.0f, 0.0f);
    sp1_hh_fx_set_tape_params(&fx, 0.0f, 0.0f, 0.0f, 0.20f); /* fast ~0.27 s brake */

    float dry_l[SP1_AUDIO_BLOCK_FRAMES], dry_r[SP1_AUDIO_BLOCK_FRAMES];
    float out_l[SP1_AUDIO_BLOCK_FRAMES], out_r[SP1_AUDIO_BLOCK_FRAMES];
    int16_t pcm[SP1_AUDIO_BLOCK_SAMPLES];
    uint32_t phase = 0U;

    /* Pre-fill buffer with 440 Hz tone */
    for (uint32_t b = 0U; b < 100U; ++b) {
        fill_sine_block(dry_l, dry_r, SP1_AUDIO_BLOCK_FRAMES, &phase, 440.0f, 0.5f);
        sp1_hh_fx_process_block(&fx, 8000U, dry_l, dry_r, NULL, NULL, NULL, NULL, NULL,
                                out_l, out_r, pcm, SP1_AUDIO_BLOCK_FRAMES);
    }
    TEST_ASSERT(sp1_hh_fx_get_brake_rate(&fx) > 0.99f);

    /* Engage Vinyl Brake for 300 blocks (600 ms) */
    sp1_hh_fx_set_live_mfx(&fx, true, false, SP1_HH_DJFX_DIV_1_16, 1.0f, false);
    float mid_rate = 1.0f;
    float final_peak = 0.0f;
    for (uint32_t b = 0U; b < 300U; ++b) {
        fill_sine_block(dry_l, dry_r, SP1_AUDIO_BLOCK_FRAMES, &phase, 440.0f, 0.5f);
        sp1_hh_fx_process_block(&fx, 8000U, dry_l, dry_r, NULL, NULL, NULL, NULL, NULL,
                                out_l, out_r, pcm, SP1_AUDIO_BLOCK_FRAMES);
        if (b == 60U) {
            mid_rate = sp1_hh_fx_get_brake_rate(&fx);
        }
        for (uint32_t i = 0U; i < SP1_AUDIO_BLOCK_FRAMES; ++i) {
            TEST_ASSERT(isfinite(out_l[i]) && isfinite(out_r[i]));
            TEST_ASSERT(fabsf(out_l[i]) <= 1.0001f);
            if (b >= 280U && fabsf(out_l[i]) > final_peak) {
                final_peak = fabsf(out_l[i]);
            }
        }
    }

    /* Rate should have slowed mid-way, hit 0 by the end, and faded to halted silence */
    TEST_ASSERT(mid_rate < 0.85f && mid_rate > 0.05f);
    TEST_ASSERT(sp1_hh_fx_get_brake_rate(&fx) < 0.01f);
    TEST_ASSERT(final_peak < 0.01f);

    /* Release Brake -> live signal returns cleanly */
    sp1_hh_fx_set_live_mfx(&fx, false, false, SP1_HH_DJFX_DIV_1_16, 1.0f, false);
    float resume_peak = 0.0f;
    for (uint32_t b = 0U; b < 20U; ++b) {
        fill_sine_block(dry_l, dry_r, SP1_AUDIO_BLOCK_FRAMES, &phase, 440.0f, 0.5f);
        sp1_hh_fx_process_block(&fx, 8000U, dry_l, dry_r, NULL, NULL, NULL, NULL, NULL,
                                out_l, out_r, pcm, SP1_AUDIO_BLOCK_FRAMES);
        if (b >= 5U) {
            for (uint32_t i = 0U; i < SP1_AUDIO_BLOCK_FRAMES; ++i) {
                if (fabsf(out_l[i]) > resume_peak) {
                    resume_peak = fabsf(out_l[i]);
                }
            }
        }
    }
    TEST_ASSERT(resume_peak > 0.35f);
}

static void test_hiphop_fx_djfx_looper_holds_audio(void) {
    static sp1_hh_fx_t fx;
    sp1_hh_fx_init(&fx);
    sp1_hh_fx_set_main_params(&fx, 0.0f, 0.50f, 0.0f, 0.0f);
    sp1_hh_fx_set_tape_params(&fx, 0.0f, 0.0f, 0.0f, 0.50f);

    float dry_l[SP1_AUDIO_BLOCK_FRAMES], dry_r[SP1_AUDIO_BLOCK_FRAMES];
    float out_l[SP1_AUDIO_BLOCK_FRAMES], out_r[SP1_AUDIO_BLOCK_FRAMES];
    uint32_t phase = 0U;

    /* Feed 200 ms of audio into vinyl buffer */
    for (uint32_t b = 0U; b < 100U; ++b) {
        fill_sine_block(dry_l, dry_r, SP1_AUDIO_BLOCK_FRAMES, &phase, 330.0f, 0.5f);
        sp1_hh_fx_process_block(&fx, 6000U, dry_l, dry_r, NULL, NULL, NULL, NULL, NULL,
                                out_l, out_r, NULL, SP1_AUDIO_BLOCK_FRAMES);
    }

    /* Engage DJFX Looper with 0.75x pitch drop, then silence live input */
    sp1_hh_fx_set_live_mfx(&fx, false, true, SP1_HH_DJFX_DIV_1_16, 0.75f, false);
    memset(dry_l, 0, sizeof(dry_l));
    memset(dry_r, 0, sizeof(dry_r));

    float loop_peak = 0.0f;
    for (uint32_t b = 0U; b < 100U; ++b) {
        sp1_hh_fx_process_block(&fx, 6000U, dry_l, dry_r, NULL, NULL, NULL, NULL, NULL,
                                out_l, out_r, NULL, SP1_AUDIO_BLOCK_FRAMES);
        for (uint32_t i = 0U; i < SP1_AUDIO_BLOCK_FRAMES; ++i) {
            TEST_ASSERT(isfinite(out_l[i]) && isfinite(out_r[i]));
            if (b >= 60U && fabsf(out_l[i]) > loop_peak) {
                loop_peak = fabsf(out_l[i]);
            }
        }
    }
    /* Captured slice should still be repeating even after 200 ms of silent input */
    TEST_ASSERT(loop_peak > 0.25f);
}

static void test_hiphop_fx_echo_comp_grit_crackle_isolator(void) {
    static sp1_hh_fx_t fx;
    sp1_hh_fx_init(&fx);
    sp1_hh_fx_set_main_params(&fx, 0.75f, 0.25f, 0.60f, 0.65f);
    sp1_hh_fx_set_tape_params(&fx, 0.70f, 0.50f, 0.70f, 0.50f);
    sp1_hh_fx_set_echo_div(&fx, SP1_HH_ECHO_DIV_1_16);
    sp1_hh_fx_set_live_mfx(&fx, false, false, SP1_HH_DJFX_DIV_1_16, 1.0f, true);

    float dry_l[SP1_AUDIO_BLOCK_FRAMES], dry_r[SP1_AUDIO_BLOCK_FRAMES];
    float send_l[SP1_AUDIO_BLOCK_FRAMES], send_r[SP1_AUDIO_BLOCK_FRAMES];
    float duck[SP1_AUDIO_BLOCK_FRAMES];
    float out_l[SP1_AUDIO_BLOCK_FRAMES], out_r[SP1_AUDIO_BLOCK_FRAMES];
    int16_t pcm[SP1_AUDIO_BLOCK_SAMPLES];
    uint32_t phase = 0U;

    /* Send short burst into echo + kick ducking */
    for (uint32_t i = 0U; i < SP1_AUDIO_BLOCK_FRAMES; ++i) {
        duck[i] = 0.85f;
    }
    for (uint32_t b = 0U; b < 15U; ++b) {
        fill_sine_block(dry_l, dry_r, SP1_AUDIO_BLOCK_FRAMES, &phase, 520.0f, 0.6f);
        memcpy(send_l, dry_l, sizeof(dry_l));
        memcpy(send_r, dry_r, sizeof(dry_r));
        sp1_hh_fx_process_block(&fx, 4800U, dry_l, dry_r, send_l, send_r, send_l, send_r, duck,
                                out_l, out_r, pcm, SP1_AUDIO_BLOCK_FRAMES);
    }
    TEST_ASSERT(sp1_hh_fx_get_pump_meter(&fx) > 0.20f);

    /* Now silence dry & send and switch isolator to HP: echo tail + crackle should remain bounded */
    sp1_hh_fx_set_main_params(&fx, 0.75f, 0.78f, 0.60f, 0.65f);
    sp1_hh_fx_set_live_mfx(&fx, false, false, SP1_HH_DJFX_DIV_1_16, 1.0f, false);
    memset(dry_l, 0, sizeof(dry_l));
    memset(dry_r, 0, sizeof(dry_r));
    memset(send_l, 0, sizeof(send_l));
    memset(send_r, 0, sizeof(send_r));
    memset(duck, 0, sizeof(duck));

    float tail_peak = 0.0f;
    for (uint32_t b = 0U; b < 250U; ++b) {
        sp1_hh_fx_process_block(&fx, 4800U, dry_l, dry_r, send_l, send_r, NULL, NULL, duck,
                                out_l, out_r, pcm, SP1_AUDIO_BLOCK_FRAMES);
        for (uint32_t i = 0U; i < SP1_AUDIO_BLOCK_FRAMES; ++i) {
            TEST_ASSERT(isfinite(out_l[i]) && isfinite(out_r[i]));
            TEST_ASSERT(fabsf(out_l[i]) <= 1.0001f);
            TEST_ASSERT(fabsf(out_r[i]) <= 1.0001f);
            if (b >= 45U && b <= 150U && fabsf(out_l[i]) > tail_peak) {
                tail_peak = fabsf(out_l[i]);
            }
        }
    }
    TEST_ASSERT(tail_peak > 0.04f);
}

static void test_hiphop_fx_isolator_slow_deadzone_exit(void) {
    static sp1_hh_fx_t fx;
    sp1_hh_fx_init(&fx);
    sp1_hh_fx_set_tape_params(&fx, 0.0f, 0.0f, 0.0f, 0.50f);

    /* Nudge isolator gently across the 0.45 deadzone boundary (< 0.002f step) */
    sp1_hh_fx_set_main_params(&fx, 0.0f, 0.4505f, 0.0f, 0.0f);
    sp1_hh_fx_set_main_params(&fx, 0.0f, 0.4495f, 0.0f, 0.0f);

    float dry_l[SP1_AUDIO_BLOCK_FRAMES], dry_r[SP1_AUDIO_BLOCK_FRAMES];
    float out_l[SP1_AUDIO_BLOCK_FRAMES], out_r[SP1_AUDIO_BLOCK_FRAMES];
    uint32_t phase = 0U;
    float peak = 0.0f;
    for (uint32_t b = 0U; b < 20U; ++b) {
        fill_sine_block(dry_l, dry_r, SP1_AUDIO_BLOCK_FRAMES, &phase, 440.0f, 0.5f);
        sp1_hh_fx_process_block(&fx, 8000U, dry_l, dry_r, NULL, NULL, NULL, NULL, NULL,
                                out_l, out_r, NULL, SP1_AUDIO_BLOCK_FRAMES);
        for (uint32_t i = 0U; i < SP1_AUDIO_BLOCK_FRAMES; ++i) {
            if (fabsf(out_l[i]) > peak) { peak = fabsf(out_l[i]); }
        }
    }
    /* Must NOT produce silence from zeroed SVF coefficients */
    TEST_ASSERT(peak > 0.35f);
}

static void test_hiphop_fx_djfx_smooth_wrap(void) {
    static sp1_hh_fx_t fx;
    sp1_hh_fx_init(&fx);
    sp1_hh_fx_set_main_params(&fx, 0.0f, 0.50f, 0.0f, 0.0f);
    sp1_hh_fx_set_tape_params(&fx, 0.0f, 0.0f, 0.0f, 0.50f);

    float dry_l[SP1_AUDIO_BLOCK_FRAMES], dry_r[SP1_AUDIO_BLOCK_FRAMES];
    float out_l[SP1_AUDIO_BLOCK_FRAMES], out_r[SP1_AUDIO_BLOCK_FRAMES];
    uint32_t phase = 0U;

    /* Pre-fill buffer with smooth 100 Hz sine wave (small per-sample slope <= 0.007) */
    for (uint32_t b = 0U; b < 120U; ++b) {
        fill_sine_block(dry_l, dry_r, SP1_AUDIO_BLOCK_FRAMES, &phase, 100.0f, 0.5f);
        sp1_hh_fx_process_block(&fx, 2400U, dry_l, dry_r, NULL, NULL, NULL, NULL, NULL,
                                out_l, out_r, NULL, SP1_AUDIO_BLOCK_FRAMES);
    }

    /* Engage DJFX Looper at 1.0x pitch and measure max sample-to-sample step across multiple wraps */
    sp1_hh_fx_set_live_mfx(&fx, false, true, SP1_HH_DJFX_DIV_1_16, 1.0f, false);
    float prev = 0.0f;
    bool have_prev = false;
    float max_step = 0.0f;
    for (uint32_t b = 0U; b < 80U; ++b) {
        sp1_hh_fx_process_block(&fx, 2400U, dry_l, dry_r, NULL, NULL, NULL, NULL, NULL,
                                out_l, out_r, NULL, SP1_AUDIO_BLOCK_FRAMES);
        for (uint32_t i = 0U; i < SP1_AUDIO_BLOCK_FRAMES; ++i) {
            if (b >= 1U && have_prev) {
                const float d = fabsf(out_l[i] - prev);
                if (d > max_step) { max_step = d; }
            }
            prev = out_l[i];
            have_prev = true;
        }
    }
    /* Smooth pre-roll crossfade keeps wrap discontinuity tiny (a 32-frame jump at 100 Hz would be >0.35) */
    TEST_ASSERT(max_step < 0.08f);
}

int main(void) {
    RUN_TEST(test_hiphop_fx_sram_budget);
    RUN_TEST(test_hiphop_fx_vinyl_brake_stop_and_release);
    RUN_TEST(test_hiphop_fx_djfx_looper_holds_audio);
    RUN_TEST(test_hiphop_fx_echo_comp_grit_crackle_isolator);
    RUN_TEST(test_hiphop_fx_isolator_slow_deadzone_exit);
    RUN_TEST(test_hiphop_fx_djfx_smooth_wrap);
    return sp1_test_summary();
}
