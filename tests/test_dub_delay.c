#include "dsp/dub_delay.h"
#include "test_harness.h"

#include <math.h>
#include <string.h>

#define BLOCK_FRAMES 96U
#define STEP_16TH_120BPM 6000U /* 125 ms @ 48 kHz */

static void test_sram_geometry(void) {
    sp1_dub_delay_t d;
    TEST_ASSERT_EQ_U32(49152U, (uint32_t)sizeof(d.buf));
    TEST_ASSERT(sizeof(sp1_dub_delay_t) < 51200U); /* < 50 KB total */
}

static void test_silence_in_silence_out(void) {
    static sp1_dub_delay_t d;
    sp1_dub_delay_init(&d);

    float zeros[BLOCK_FRAMES];
    float out_l[BLOCK_FRAMES];
    float out_r[BLOCK_FRAMES];
    int16_t pcm[BLOCK_FRAMES * 2U];
    memset(zeros, 0, sizeof(zeros));

    for (uint32_t b = 0U; b < 40U; ++b) {
        sp1_dub_delay_process_block(&d, STEP_16TH_120BPM,
                                    zeros, zeros, zeros, zeros,
                                    NULL, NULL, NULL,
                                    out_l, out_r, pcm, BLOCK_FRAMES);
        for (uint32_t i = 0U; i < BLOCK_FRAMES; ++i) {
            TEST_ASSERT(isfinite(out_l[i]) && isfinite(out_r[i]));
            TEST_ASSERT_FLOAT_NEAR(0.0f, out_l[i], 1.0e-6f);
            TEST_ASSERT_FLOAT_NEAR(0.0f, out_r[i], 1.0e-6f);
            TEST_ASSERT_EQ_INT(0, pcm[i * 2U]);
            TEST_ASSERT_EQ_INT(0, pcm[i * 2U + 1U]);
        }
    }

    float energy[SP1_DUB_DELAY_LINES];
    sp1_dub_delay_get_energy(&d, energy);
    for (uint32_t i = 0U; i < SP1_DUB_DELAY_LINES; ++i) {
        TEST_ASSERT_FLOAT_NEAR(0.0f, energy[i], 1.0e-6f);
    }
}

static void test_all_routes_stability_max_feedback(void) {
    static sp1_dub_delay_t d;
    float dry[BLOCK_FRAMES];
    float send[BLOCK_FRAMES];
    float out_l[BLOCK_FRAMES];
    float out_r[BLOCK_FRAMES];
    memset(dry, 0, sizeof(dry));

    for (uint32_t r = 0U; r < (uint32_t)SP1_DUB_ROUTE_COUNT; ++r) {
        sp1_dub_delay_init(&d);
        sp1_dub_delay_set_route(&d, (sp1_dub_route_t)r);
        sp1_dub_delay_set_params(&d, 1.0f, 0.75f, 1.0f, 1.0f);
        sp1_dub_delay_set_wow(&d, 1.0f);
        sp1_dub_delay_set_throw(&d, true);

        float max_abs = 0.0f;
        /* Feed 200 ms burst then let ring for 2 seconds */
        for (uint32_t b = 0U; b < 1100U; ++b) {
            for (uint32_t i = 0U; i < BLOCK_FRAMES; ++i) {
                if (b < 100U) {
                    const float ph = (float)((b * BLOCK_FRAMES) + i) * 0.04f;
                    send[i] = 0.8f * sinf(ph);
                } else {
                    send[i] = 0.0f;
                }
            }
            sp1_dub_delay_process_block(&d, STEP_16TH_120BPM,
                                        dry, dry, send, send,
                                        NULL, NULL, NULL,
                                        out_l, out_r, NULL, BLOCK_FRAMES);
            for (uint32_t i = 0U; i < BLOCK_FRAMES; ++i) {
                TEST_ASSERT(isfinite(out_l[i]) && isfinite(out_r[i]));
                const float al = fabsf(out_l[i]);
                const float ar = fabsf(out_r[i]);
                TEST_ASSERT(al <= 1.0001f);
                TEST_ASSERT(ar <= 1.0001f);
                if (al > max_abs) {
                    max_abs = al;
                }
                if (ar > max_abs) {
                    max_abs = ar;
                }
            }
        }
        TEST_ASSERT(max_abs > 0.05f);
    }
}

static void test_isolated_route_zero_crossbleed(void) {
    static sp1_dub_delay_t d;
    sp1_dub_delay_init(&d);
    sp1_dub_delay_set_route(&d, SP1_DUB_ROUTE_ISOLATED);
    sp1_dub_delay_set_params(&d, 0.70f, 0.85f, 0.20f, 1.0f);
    sp1_dub_delay_set_time(&d, 0.0f, false); /* 1/16 = 125 ms */

    float zeros[BLOCK_FRAMES];
    float send_l[BLOCK_FRAMES];
    float out_l[BLOCK_FRAMES];
    float out_r[BLOCK_FRAMES];
    memset(zeros, 0, sizeof(zeros));

    /* Feed ONLY Left channel (lines A and C); Right (lines B and D) must stay silent */
    for (uint32_t b = 0U; b < 250U; ++b) {
        for (uint32_t i = 0U; i < BLOCK_FRAMES; ++i) {
            send_l[i] = (b < 20U) ? 0.6f * sinf((float)(b * BLOCK_FRAMES + i) * 0.03f) : 0.0f;
        }
        sp1_dub_delay_process_block(&d, STEP_16TH_120BPM,
                                    zeros, zeros, send_l, zeros,
                                    NULL, NULL, NULL,
                                    out_l, out_r, NULL, BLOCK_FRAMES);
    }

    float energy[SP1_DUB_DELAY_LINES];
    sp1_dub_delay_get_energy(&d, energy);
    TEST_ASSERT(energy[0] > 0.01f);
    TEST_ASSERT(energy[2] > 0.01f);
    TEST_ASSERT_FLOAT_NEAR(0.0f, energy[1], 1.0e-5f);
    TEST_ASSERT_FLOAT_NEAR(0.0f, energy[3], 1.0e-5f);
}

static void test_chain_propagation_and_energy_followers(void) {
    static sp1_dub_delay_t d;
    sp1_dub_delay_init(&d);
    sp1_dub_delay_set_route(&d, SP1_DUB_ROUTE_CHAIN);
    sp1_dub_delay_set_params(&d, 0.65f, 0.85f, 0.20f, 1.0f);
    sp1_dub_delay_set_time(&d, 0.0f, false); /* 1/16 = 125 ms base */
    sp1_dub_delay_set_ratio_preset(&d, SP1_DUB_RATIO_TIGHT); /* 1x, 1x, 1.5x, 2x */

    float zeros[BLOCK_FRAMES];
    float send[BLOCK_FRAMES];
    float out_l[BLOCK_FRAMES];
    float out_r[BLOCK_FRAMES];
    memset(zeros, 0, sizeof(zeros));

    float peak_e[SP1_DUB_DELAY_LINES] = { 0.0f, 0.0f, 0.0f, 0.0f };

    /* 50 ms burst, then 1.2 s tail so signal walks A -> B -> C -> D */
    for (uint32_t b = 0U; b < 600U; ++b) {
        for (uint32_t i = 0U; i < BLOCK_FRAMES; ++i) {
            send[i] = (b < 25U) ? 0.7f * sinf((float)(b * BLOCK_FRAMES + i) * 0.05f) : 0.0f;
        }
        sp1_dub_delay_process_block(&d, STEP_16TH_120BPM,
                                    zeros, zeros, send, send,
                                    NULL, NULL, NULL,
                                    out_l, out_r, NULL, BLOCK_FRAMES);
        float e[SP1_DUB_DELAY_LINES];
        sp1_dub_delay_get_energy(&d, e);
        for (uint32_t k = 0U; k < SP1_DUB_DELAY_LINES; ++k) {
            if (e[k] > peak_e[k]) {
                peak_e[k] = e[k];
            }
        }
    }

    for (uint32_t k = 0U; k < SP1_DUB_DELAY_LINES; ++k) {
        TEST_ASSERT(peak_e[k] > 0.05f);
    }
}

static void test_time_div_and_ratio_presets(void) {
    static sp1_dub_delay_t d;
    sp1_dub_delay_init(&d);

    sp1_dub_delay_set_time(&d, 0.0f, false);
    TEST_ASSERT_EQ_INT(SP1_DUB_DIV_1_16, sp1_dub_delay_get_div(&d));
    sp1_dub_delay_set_time(&d, 1.0f, false);
    TEST_ASSERT_EQ_INT(SP1_DUB_DIV_DOT_1_4, sp1_dub_delay_get_div(&d));

    sp1_dub_delay_set_ratio_norm(&d, 0.0f);
    TEST_ASSERT_EQ_INT(SP1_DUB_RATIO_CLASSIC, sp1_dub_delay_get_ratio_preset(&d));
    sp1_dub_delay_set_ratio_norm(&d, 0.99f);
    TEST_ASSERT_EQ_INT(SP1_DUB_RATIO_HALFTIME, sp1_dub_delay_get_ratio_preset(&d));
}

static void test_hold_freeze_and_speeds(void) {
    static sp1_dub_delay_t d;
    sp1_dub_delay_init(&d);
    sp1_dub_delay_set_route(&d, SP1_DUB_ROUTE_ISOLATED);
    sp1_dub_delay_set_params(&d, 0.50f, 0.85f, 0.20f, 1.0f);
    sp1_dub_delay_set_time(&d, 0.0f, false); /* 1/16 = 125 ms */

    float zeros[BLOCK_FRAMES];
    float send[BLOCK_FRAMES];
    float out_l[BLOCK_FRAMES];
    float out_r[BLOCK_FRAMES];
    memset(zeros, 0, sizeof(zeros));

    /* Fill delay lines for 300 ms */
    for (uint32_t b = 0U; b < 150U; ++b) {
        for (uint32_t i = 0U; i < BLOCK_FRAMES; ++i) {
            send[i] = 0.65f * sinf((float)(b * BLOCK_FRAMES + i) * 0.045f);
        }
        sp1_dub_delay_process_block(&d, STEP_16TH_120BPM,
                                    zeros, zeros, send, send,
                                    NULL, NULL, NULL,
                                    out_l, out_r, NULL, BLOCK_FRAMES);
    }

    /* Freeze all 4 lines and verify buffer doesn't mutate & audio loops at all 4 speeds */
    sp1_dub_delay_set_hold(&d, SP1_DUB_HOLD_ALL);
    int16_t snap_a = d.buf[0][100];

    for (uint32_t sp = 0U; sp < (uint32_t)SP1_DUB_SPEED_COUNT; ++sp) {
        sp1_dub_delay_set_hold_speed(&d, (sp1_dub_hold_speed_t)sp);
        float rms_acc = 0.0f;
        for (uint32_t b = 0U; b < 150U; ++b) {
            sp1_dub_delay_process_block(&d, STEP_16TH_120BPM,
                                        zeros, zeros, zeros, zeros,
                                        NULL, NULL, NULL,
                                        out_l, out_r, NULL, BLOCK_FRAMES);
            for (uint32_t i = 0U; i < BLOCK_FRAMES; ++i) {
                TEST_ASSERT(isfinite(out_l[i]) && isfinite(out_r[i]));
                rms_acc += out_l[i] * out_l[i];
            }
        }
        TEST_ASSERT(rms_acc > 1.0f); /* Frozen loop sustains indefinitely */
    }
    TEST_ASSERT_EQ_INT(snap_a, d.buf[0][100]);
}

static void test_reverse_live_and_frozen(void) {
    static sp1_dub_delay_t d;
    sp1_dub_delay_init(&d);
    sp1_dub_delay_set_params(&d, 0.60f, 0.80f, 0.25f, 1.0f);
    sp1_dub_delay_set_time(&d, 0.0f, false);

    float zeros[BLOCK_FRAMES];
    float send[BLOCK_FRAMES];
    float out_l[BLOCK_FRAMES];
    float out_r[BLOCK_FRAMES];
    memset(zeros, 0, sizeof(zeros));

    /* Prime delay lines */
    for (uint32_t b = 0U; b < 120U; ++b) {
        for (uint32_t i = 0U; i < BLOCK_FRAMES; ++i) {
            send[i] = 0.6f * sinf((float)(b * BLOCK_FRAMES + i) * 0.04f);
        }
        sp1_dub_delay_process_block(&d, STEP_16TH_120BPM,
                                    zeros, zeros, send, send,
                                    NULL, NULL, NULL,
                                    out_l, out_r, NULL, BLOCK_FRAMES);
    }

    /* Live Reverse */
    sp1_dub_delay_set_reverse(&d, true);
    float energy_live = 0.0f;
    for (uint32_t b = 0U; b < 200U; ++b) {
        sp1_dub_delay_process_block(&d, STEP_16TH_120BPM,
                                    zeros, zeros, zeros, zeros,
                                    NULL, NULL, NULL,
                                    out_l, out_r, NULL, BLOCK_FRAMES);
        for (uint32_t i = 0U; i < BLOCK_FRAMES; ++i) {
            TEST_ASSERT(isfinite(out_l[i]) && isfinite(out_r[i]));
            energy_live += fabsf(out_l[i]);
        }
    }
    TEST_ASSERT(energy_live > 5.0f);

    /* Hold + Reverse -> Unhold while still Reverse */
    sp1_dub_delay_set_hold(&d, SP1_DUB_HOLD_LINE_A);
    sp1_dub_delay_process_block(&d, STEP_16TH_120BPM,
                                zeros, zeros, zeros, zeros,
                                NULL, NULL, NULL,
                                out_l, out_r, NULL, BLOCK_FRAMES);
    sp1_dub_delay_set_hold(&d, SP1_DUB_HOLD_OFF);
    sp1_dub_delay_process_block(&d, STEP_16TH_120BPM,
                                zeros, zeros, zeros, zeros,
                                NULL, NULL, NULL,
                                out_l, out_r, NULL, BLOCK_FRAMES);
    TEST_ASSERT(isfinite(out_l[0]) && isfinite(out_r[0]));
}

static void test_purge_clears_to_silence(void) {
    static sp1_dub_delay_t d;
    sp1_dub_delay_init(&d);
    sp1_dub_delay_set_params(&d, 0.85f, 0.80f, 0.30f, 1.0f);
    sp1_dub_delay_set_time(&d, 0.0f, false);

    float zeros[BLOCK_FRAMES];
    float send[BLOCK_FRAMES];
    float out_l[BLOCK_FRAMES];
    float out_r[BLOCK_FRAMES];
    memset(zeros, 0, sizeof(zeros));

    /* Fill delay lines with loud echoes */
    for (uint32_t b = 0U; b < 150U; ++b) {
        for (uint32_t i = 0U; i < BLOCK_FRAMES; ++i) {
            send[i] = 0.7f * sinf((float)(b * BLOCK_FRAMES + i) * 0.05f);
        }
        sp1_dub_delay_process_block(&d, STEP_16TH_120BPM,
                                    zeros, zeros, send, send,
                                    NULL, NULL, NULL,
                                    out_l, out_r, NULL, BLOCK_FRAMES);
    }

    float e_before[SP1_DUB_DELAY_LINES];
    sp1_dub_delay_get_energy(&d, e_before);
    TEST_ASSERT(e_before[0] > 0.1f);

    /* Trigger Purge (~40 ms fade + 8 ms amortized clear = 48 ms = 24 blocks) */
    sp1_dub_delay_trigger_purge(&d);
    for (uint32_t b = 0U; b < 30U; ++b) {
        sp1_dub_delay_process_block(&d, STEP_16TH_120BPM,
                                    zeros, zeros, zeros, zeros,
                                    NULL, NULL, NULL,
                                    out_l, out_r, NULL, BLOCK_FRAMES);
    }
    TEST_ASSERT(!d.purge_clearing);
    TEST_ASSERT_EQ_INT(0, d.buf[0][0]);
    TEST_ASSERT_EQ_INT(0, d.buf[3][SP1_DUB_DELAY_LINE_LEN - 1U]);

    /* After Purge completes, output and energy meters must be completely silent */
    sp1_dub_delay_process_block(&d, STEP_16TH_120BPM,
                                zeros, zeros, zeros, zeros,
                                NULL, NULL, NULL,
                                out_l, out_r, NULL, BLOCK_FRAMES);
    for (uint32_t i = 0U; i < BLOCK_FRAMES; ++i) {
        TEST_ASSERT_FLOAT_NEAR(0.0f, out_l[i], 1.0e-5f);
        TEST_ASSERT_FLOAT_NEAR(0.0f, out_r[i], 1.0e-5f);
    }
    float e_after[SP1_DUB_DELAY_LINES];
    sp1_dub_delay_get_energy(&d, e_after);
    for (uint32_t k = 0U; k < SP1_DUB_DELAY_LINES; ++k) {
        TEST_ASSERT_FLOAT_NEAR(0.0f, e_after[k], 1.0e-5f);
    }
}

static void test_sidechain_ducking(void) {
    static sp1_dub_delay_t d1;
    static sp1_dub_delay_t d2;
    sp1_dub_delay_init(&d1);
    sp1_dub_delay_init(&d2);
    sp1_dub_delay_set_params(&d1, 0.70f, 0.80f, 0.20f, 1.0f);
    sp1_dub_delay_set_params(&d2, 0.70f, 0.80f, 0.20f, 1.0f);
    sp1_dub_delay_set_duck_depth(&d1, 0.60f);
    sp1_dub_delay_set_duck_depth(&d2, 0.60f);
    sp1_dub_delay_set_time(&d1, 0.0f, false);
    sp1_dub_delay_set_time(&d2, 0.0f, false);

    float zeros[BLOCK_FRAMES];
    float ones[BLOCK_FRAMES];
    float send[BLOCK_FRAMES];
    float out_noduck[BLOCK_FRAMES];
    float out_duck[BLOCK_FRAMES];
    float out_r[BLOCK_FRAMES];
    memset(zeros, 0, sizeof(zeros));
    for (uint32_t i = 0U; i < BLOCK_FRAMES; ++i) {
        ones[i] = 1.0f;
    }

    float sum_noduck = 0.0f;
    float sum_duck = 0.0f;
    for (uint32_t b = 0U; b < 150U; ++b) {
        for (uint32_t i = 0U; i < BLOCK_FRAMES; ++i) {
            send[i] = 0.6f * sinf((float)(b * BLOCK_FRAMES + i) * 0.05f);
        }
        sp1_dub_delay_process_block(&d1, STEP_16TH_120BPM,
                                    zeros, zeros, send, send,
                                    NULL, NULL, zeros,
                                    out_noduck, out_r, NULL, BLOCK_FRAMES);
        sp1_dub_delay_process_block(&d2, STEP_16TH_120BPM,
                                    zeros, zeros, send, send,
                                    NULL, NULL, ones,
                                    out_duck, out_r, NULL, BLOCK_FRAMES);
        if (b >= 100U) {
            for (uint32_t i = 0U; i < BLOCK_FRAMES; ++i) {
                sum_noduck += fabsf(out_noduck[i]);
                sum_duck += fabsf(out_duck[i]);
            }
        }
    }
    TEST_ASSERT(sum_noduck > 1.0f);
    TEST_ASSERT(sum_duck < (sum_noduck * 0.55f));
}

static void test_fast_pcm_parity_and_purge_retrigger_hold_release(void) {
    static sp1_dub_delay_t d_float;
    static sp1_dub_delay_t d_pcm;
    sp1_dub_delay_init(&d_float);
    sp1_dub_delay_init(&d_pcm);
    sp1_dub_delay_set_params(&d_float, 0.72f, 0.65f, 0.35f, 0.60f);
    sp1_dub_delay_set_params(&d_pcm, 0.72f, 0.65f, 0.35f, 0.60f);
    sp1_dub_delay_set_time(&d_float, 0.25f, false);
    sp1_dub_delay_set_time(&d_pcm, 0.25f, false);

    float dry_l[BLOCK_FRAMES], dry_r[BLOCK_FRAMES];
    float send_l[BLOCK_FRAMES], send_r[BLOCK_FRAMES];
    float out_l[BLOCK_FRAMES], out_r[BLOCK_FRAMES];
    int16_t pcm_ref[BLOCK_FRAMES * 2U];
    int16_t pcm_fast[BLOCK_FRAMES * 2U];

    /* Include a 1-sample impulse on index 1 (would be dropped by naive 8x subsampling) */
    for (uint32_t b = 0U; b < 60U; ++b) {
        memset(dry_l, 0, sizeof(dry_l));
        memset(dry_r, 0, sizeof(dry_r));
        memset(send_l, 0, sizeof(send_l));
        memset(send_r, 0, sizeof(send_r));
        if (b == 0U) {
            send_l[1] = 0.90f;
            send_r[3] = 0.90f;
        }
        sp1_dub_delay_process_block(&d_float, STEP_16TH_120BPM,
                                    dry_l, dry_r, send_l, send_r,
                                    NULL, NULL, NULL,
                                    out_l, out_r, pcm_ref, BLOCK_FRAMES);
        sp1_dub_delay_process_block(&d_pcm, STEP_16TH_120BPM,
                                    dry_l, dry_r, send_l, send_r,
                                    NULL, NULL, NULL,
                                    NULL, NULL, pcm_fast, BLOCK_FRAMES);
        for (uint32_t i = 0U; i < BLOCK_FRAMES * 2U; ++i) {
            int32_t diff = (int32_t)pcm_ref[i] - (int32_t)pcm_fast[i];
            if (diff < 0) { diff = -diff; }
            TEST_ASSERT(diff <= 2);
        }
    }

    /* Hold active + Purge -> auto-releases Hold, and re-triggering Purge during purge_clearing produces no gain spike */
    sp1_dub_delay_set_hold(&d_float, SP1_DUB_HOLD_ALL);
    TEST_ASSERT_EQ_INT(SP1_DUB_HOLD_ALL, d_float.hold_mode);
    sp1_dub_delay_trigger_purge(&d_float);
    TEST_ASSERT_EQ_INT(SP1_DUB_HOLD_OFF, d_float.hold_mode);
    for (uint32_t k = 0U; k < SP1_DUB_DELAY_LINES; ++k) {
        TEST_ASSERT_EQ_U32(0U, d_float.line_frozen[k]);
    }

    /* Advance into the purge_clearing window (stops right after the 40 ms fade-out) */
    memset(dry_l, 0, sizeof(dry_l));
    memset(dry_r, 0, sizeof(dry_r));
    memset(send_l, 0, sizeof(send_l));
    memset(send_r, 0, sizeof(send_r));
    for (uint32_t b = 0U; b < 30U && !d_float.purge_clearing; ++b) {
        sp1_dub_delay_process_block(&d_float, STEP_16TH_120BPM,
                                    dry_l, dry_r, send_l, send_r,
                                    NULL, NULL, NULL,
                                    out_l, out_r, NULL, BLOCK_FRAMES);
    }
    TEST_ASSERT(d_float.purge_clearing);
    /* Re-trigger Purge mid-clear: must be ignored so purge_gain stays 0.0f */
    sp1_dub_delay_trigger_purge(&d_float);
    TEST_ASSERT(d_float.purge_clearing);
    TEST_ASSERT_FLOAT_NEAR(0.0f, d_float.purge_gain, 1.0e-6f);
}

int main(void) {
    RUN_TEST(test_sram_geometry);
    RUN_TEST(test_silence_in_silence_out);
    RUN_TEST(test_all_routes_stability_max_feedback);
    RUN_TEST(test_isolated_route_zero_crossbleed);
    RUN_TEST(test_chain_propagation_and_energy_followers);
    RUN_TEST(test_time_div_and_ratio_presets);
    RUN_TEST(test_hold_freeze_and_speeds);
    RUN_TEST(test_reverse_live_and_frozen);
    RUN_TEST(test_purge_clears_to_silence);
    RUN_TEST(test_sidechain_ducking);
    RUN_TEST(test_fast_pcm_parity_and_purge_retrigger_hold_release);
    return sp1_test_summary();
}
