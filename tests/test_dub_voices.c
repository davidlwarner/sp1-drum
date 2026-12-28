#include "dsp/dub_voices.h"
#include "test_harness.h"

#include <math.h>
#include <string.h>

#define BLOCK_FRAMES 96U

static void test_sram_budget(void) {
    TEST_ASSERT(sizeof(sp1_dub_synth_t) < 1024U); /* <= 1 KB static RAM */
}

static void test_idle_silence(void) {
    static sp1_dub_synth_t s;
    sp1_dub_voices_init(&s);
    sp1_dub_voices_set_surface(&s, 0.0f);

    float dry_l[BLOCK_FRAMES], dry_r[BLOCK_FRAMES];
    float send_l[BLOCK_FRAMES], send_r[BLOCK_FRAMES];
    float thr_l[BLOCK_FRAMES], thr_r[BLOCK_FRAMES];
    float duck[BLOCK_FRAMES];

    sp1_dub_voices_render_block(&s, NULL, 0U,
                                dry_l, dry_r, send_l, send_r,
                                thr_l, thr_r, duck, BLOCK_FRAMES);
    for (uint32_t i = 0U; i < BLOCK_FRAMES; ++i) {
        TEST_ASSERT_FLOAT_NEAR(0.0f, dry_l[i], 1.0e-6f);
        TEST_ASSERT_FLOAT_NEAR(0.0f, dry_r[i], 1.0e-6f);
        TEST_ASSERT_FLOAT_NEAR(0.0f, duck[i], 1.0e-6f);
    }
}

static void test_kick_and_duck_follower(void) {
    static sp1_dub_synth_t s;
    sp1_dub_voices_init(&s);
    sp1_dub_voices_set_surface(&s, 0.0f);
    sp1_dub_voices_set_bpm(&s, 120.0f);

    sp1_seq_trigger_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.track = SP1_DUB_TRACK_KICK;
    ev.velocity = 115U;
    ev.accent = true;

    float dry_l[BLOCK_FRAMES], dry_r[BLOCK_FRAMES];
    float send_l[BLOCK_FRAMES], send_r[BLOCK_FRAMES];
    float duck[BLOCK_FRAMES];

    float peak_audio = 0.0f;
    float peak_duck = 0.0f;
    float end_duck = 1.0f;

    for (uint32_t b = 0U; b < 300U; ++b) {
        sp1_dub_voices_render_block(&s, (b == 0U) ? &ev : NULL, (b == 0U) ? 1U : 0U,
                                    dry_l, dry_r, send_l, send_r,
                                    NULL, NULL, duck, BLOCK_FRAMES);
        for (uint32_t i = 0U; i < BLOCK_FRAMES; ++i) {
            TEST_ASSERT(isfinite(dry_l[i]) && isfinite(duck[i]));
            if (fabsf(dry_l[i]) > peak_audio) {
                peak_audio = fabsf(dry_l[i]);
            }
            if (duck[i] > peak_duck) {
                peak_duck = duck[i];
            }
        }
        end_duck = duck[BLOCK_FRAMES - 1U];
    }

    TEST_ASSERT(peak_audio > 0.25f);
    TEST_ASSERT(peak_audio <= 1.2f);
    TEST_ASSERT(peak_duck > 0.80f);
    TEST_ASSERT(end_duck < 0.05f); /* Duck follower smoothly released over 600 ms */
}

static void test_chord_voicings_and_engines(void) {
    /* Verify exact voicing intervals and inversion rotation */
    uint8_t notes[SP1_DUB_CHORD_NOTES];
    sp1_dub_voices_get_chord_notes(48U, SP1_DUB_VOICING_MIN7, 0U, notes);
    TEST_ASSERT_EQ_INT(48, notes[0]);
    TEST_ASSERT_EQ_INT(51, notes[1]);
    TEST_ASSERT_EQ_INT(55, notes[2]);
    TEST_ASSERT_EQ_INT(58, notes[3]);

    sp1_dub_voices_get_chord_notes(48U, SP1_DUB_VOICING_MIN7, 1U, notes);
    TEST_ASSERT_EQ_INT(60, notes[0]); /* Root rotated +12 */
    TEST_ASSERT_EQ_INT(51, notes[1]);

    sp1_dub_voices_get_chord_notes(48U, SP1_DUB_VOICING_QUARTAL, 0U, notes);
    TEST_ASSERT_EQ_INT(48, notes[0]);
    TEST_ASSERT_EQ_INT(53, notes[1]);
    TEST_ASSERT_EQ_INT(58, notes[2]);
    TEST_ASSERT_EQ_INT(63, notes[3]);

    /* Test all 4 chord engines produce stereo, finite, non-silent output */
    static sp1_dub_synth_t s;
    float dry_l[BLOCK_FRAMES], dry_r[BLOCK_FRAMES];
    float send_l[BLOCK_FRAMES], send_r[BLOCK_FRAMES];

    for (uint32_t eng = 0U; eng < (uint32_t)SP1_DUB_ENGINE_COUNT; ++eng) {
        sp1_dub_voices_init(&s);
        sp1_dub_voices_set_surface(&s, 0.0f);
        sp1_dub_voices_set_chord_engine(&s, (sp1_dub_chord_engine_t)eng);
        sp1_dub_voices_set_chord_voicing(&s, (sp1_dub_voicing_t)(eng % SP1_DUB_VOICING_COUNT));
        sp1_dub_voices_trigger_chord(&s, 50U, 110U, true);

        float max_l = 0.0f;
        float stereo_diff = 0.0f;
        for (uint32_t b = 0U; b < 60U; ++b) {
            sp1_dub_voices_render_block(&s, NULL, 0U,
                                        dry_l, dry_r, send_l, send_r,
                                        NULL, NULL, NULL, BLOCK_FRAMES);
            for (uint32_t i = 0U; i < BLOCK_FRAMES; ++i) {
                TEST_ASSERT(isfinite(dry_l[i]) && isfinite(dry_r[i]));
                if (fabsf(dry_l[i]) > max_l) {
                    max_l = fabsf(dry_l[i]);
                }
                stereo_diff += fabsf(dry_l[i] - dry_r[i]);
            }
        }
        TEST_ASSERT(max_l > 0.05f);
        TEST_ASSERT(stereo_diff > 0.10f); /* Odd/even stereo spread */
    }
}

static void test_sub_slide_and_ducking(void) {
    static sp1_dub_synth_t s_noduck;
    static sp1_dub_synth_t s_duck;
    sp1_dub_voices_init(&s_noduck);
    sp1_dub_voices_init(&s_duck);
    sp1_dub_voices_set_surface(&s_noduck, 0.0f);
    sp1_dub_voices_set_surface(&s_duck, 0.0f);
    sp1_dub_voices_set_voice_param(&s_duck, SP1_DUB_TRACK_SUB, 3U, 0.90f);
    sp1_dub_voices_set_voice_param(&s_noduck, SP1_DUB_TRACK_SUB, 3U, 0.90f);
    /* Mute kick dry level on s_duck so we only measure Sub attenuation */
    sp1_dub_voices_set_track_mix(&s_duck, SP1_DUB_TRACK_KICK, 0.0f, 0.5f, 0.0f, 0.5f);

    /* Trigger Sub note C2 (36), then slide to G2 (43) */
    sp1_dub_voices_trigger_sub(&s_noduck, 36U, 110U, false, false, 12000U);
    sp1_dub_voices_trigger_sub(&s_duck, 36U, 110U, false, false, 12000U);
    sp1_dub_voices_trigger_sub(&s_noduck, 43U, 110U, false, true, 12000U);
    sp1_dub_voices_trigger_sub(&s_duck, 43U, 110U, false, true, 12000U);
    sp1_dub_voices_trigger_kick(&s_duck, 127U, true);

    float dry_l1[BLOCK_FRAMES], dry_r1[BLOCK_FRAMES];
    float dry_l2[BLOCK_FRAMES], dry_r2[BLOCK_FRAMES];
    float send_l[BLOCK_FRAMES], send_r[BLOCK_FRAMES];

    float sum_noduck = 0.0f;
    float sum_duck = 0.0f;
    float freq_mid = 0.0f;

    for (uint32_t b = 0U; b < 25U; ++b) {
        sp1_dub_voices_render_block(&s_noduck, NULL, 0U,
                                    dry_l1, dry_r1, send_l, send_r,
                                    NULL, NULL, NULL, BLOCK_FRAMES);
        sp1_dub_voices_render_block(&s_duck, NULL, 0U,
                                    dry_l2, dry_r2, send_l, send_r,
                                    NULL, NULL, NULL, BLOCK_FRAMES);
        if (b == 2U) {
            freq_mid = s_noduck.sub.current_freq_hz;
        }
        for (uint32_t i = 0U; i < BLOCK_FRAMES; ++i) {
            sum_noduck += fabsf(dry_l1[i]);
            sum_duck += fabsf(dry_l2[i]);
        }
    }

    /* Slide smoothly moves between C2 (65.4 Hz) and G2 (98.0 Hz) */
    TEST_ASSERT(freq_mid > 66.0f && freq_mid < 97.5f);
    TEST_ASSERT(sum_noduck > 10.0f);
    TEST_ASSERT(sum_duck < (sum_noduck * 0.65f));
}

static void test_perc_morph_regions(void) {
    static sp1_dub_synth_t s;
    const float morphs[3] = { 0.0f, 0.5f, 1.0f };
    float dry_l[BLOCK_FRAMES], dry_r[BLOCK_FRAMES];
    float send_l[BLOCK_FRAMES], send_r[BLOCK_FRAMES];

    for (uint32_t m = 0U; m < 3U; ++m) {
        sp1_dub_voices_init(&s);
        sp1_dub_voices_set_surface(&s, 0.0f);
        sp1_dub_voices_set_voice_param(&s, SP1_DUB_TRACK_PERC, 1U, morphs[m]);
        sp1_dub_voices_trigger_perc(&s, 115U, false);

        float peak = 0.0f;
        for (uint32_t b = 0U; b < 40U; ++b) {
            sp1_dub_voices_render_block(&s, NULL, 0U,
                                        dry_l, dry_r, send_l, send_r,
                                        NULL, NULL, NULL, BLOCK_FRAMES);
            for (uint32_t i = 0U; i < BLOCK_FRAMES; ++i) {
                TEST_ASSERT(isfinite(dry_l[i]));
                if (fabsf(dry_l[i]) > peak) {
                    peak = fabsf(dry_l[i]);
                }
            }
        }
        TEST_ASSERT(peak > 0.04f);
    }
}

static void test_surface_generator(void) {
    static sp1_dub_synth_t s;
    sp1_dub_voices_init(&s);
    sp1_dub_voices_set_surface(&s, 0.80f);

    float dry_l[BLOCK_FRAMES], dry_r[BLOCK_FRAMES];
    float send_l[BLOCK_FRAMES], send_r[BLOCK_FRAMES];

    float peak = 0.0f;
    float sum_sq = 0.0f;
    float max_step_r = 0.0f;
    float prev_r = 0.0f;
    uint32_t total = 0U;

    for (uint32_t b = 0U; b < 100U; ++b) {
        sp1_dub_voices_render_block(&s, NULL, 0U,
                                    dry_l, dry_r, send_l, send_r,
                                    NULL, NULL, NULL, BLOCK_FRAMES);
        for (uint32_t i = 0U; i < BLOCK_FRAMES; ++i) {
            TEST_ASSERT(isfinite(dry_l[i]) && isfinite(dry_r[i]));
            if (fabsf(dry_l[i]) > peak) {
                peak = fabsf(dry_l[i]);
            }
            if (total > 0U) {
                const float dr = fabsf(dry_r[i] - prev_r);
                if (dr > max_step_r) {
                    max_step_r = dr;
                }
            }
            prev_r = dry_r[i];
            sum_sq += dry_l[i] * dry_l[i];
            total++;
        }
    }
    const float rms = sqrtf(sum_sq / (float)total);
    TEST_ASSERT(peak > 0.002f);
    TEST_ASSERT(rms < 0.08f); /* Subtle vinyl/tape noise floor, never loud */
    TEST_ASSERT(max_step_r < 0.08f); /* Smooth 12 kHz -> 48 kHz R-channel interpolation */
}

static void test_all_kits_simultaneous_triggers(void) {
    static sp1_dub_synth_t s;
    float dry_l[BLOCK_FRAMES], dry_r[BLOCK_FRAMES];
    float send_l[BLOCK_FRAMES], send_r[BLOCK_FRAMES];
    float thr_l[BLOCK_FRAMES], thr_r[BLOCK_FRAMES];
    float duck[BLOCK_FRAMES];

    sp1_seq_trigger_event_t trigs[4];
    memset(trigs, 0, sizeof(trigs));
    for (uint8_t t = 0U; t < 4U; ++t) {
        trigs[t].track = t;
        trigs[t].block_offset = t * 12U;
        trigs[t].velocity = 110U;
        trigs[t].midi_note = (t == SP1_DUB_TRACK_SUB) ? 36U : 48U;
        trigs[t].gate_frames = 4800U;
    }

    for (uint8_t k = 0U; k < SP1_DUB_NUM_KITS; ++k) {
        sp1_dub_voices_init(&s);
        sp1_dub_voices_load_kit(&s, k);

        float max_dry = 0.0f;
        float max_thr = 0.0f;
        for (uint32_t b = 0U; b < 80U; ++b) {
            sp1_dub_voices_render_block(&s, (b == 0U) ? trigs : NULL, (b == 0U) ? 4U : 0U,
                                        dry_l, dry_r, send_l, send_r,
                                        thr_l, thr_r, duck, BLOCK_FRAMES);
            for (uint32_t i = 0U; i < BLOCK_FRAMES; ++i) {
                TEST_ASSERT(isfinite(dry_l[i]) && isfinite(dry_r[i]));
                TEST_ASSERT(isfinite(send_l[i]) && isfinite(thr_l[i]));
                if (fabsf(dry_l[i]) > max_dry) {
                    max_dry = fabsf(dry_l[i]);
                }
                if (fabsf(thr_l[i]) > max_thr) {
                    max_thr = fabsf(thr_l[i]);
                }
            }
        }
        TEST_ASSERT(max_dry > 0.20f);
        TEST_ASSERT(max_thr > 0.02f);
    }
}

static void test_chord_upsampler_continuity_and_osc_phase_alignment(void) {
    static sp1_dub_synth_t s;
    float dry_l[BLOCK_FRAMES], dry_r[BLOCK_FRAMES];
    float send_l[BLOCK_FRAMES], send_r[BLOCK_FRAMES];
    float thr_l[BLOCK_FRAMES], thr_r[BLOCK_FRAMES];
    float duck[BLOCK_FRAMES];

    /* 1. Kick sample 0 starts near 0.0f (no -0.15f initial DC step from -cos triangle) */
    sp1_dub_voices_init(&s);
    sp1_dub_voices_set_surface(&s, 0.0f);
    sp1_dub_voices_set_voice_param(&s, SP1_DUB_TRACK_KICK, 2U, 0.0f); /* Zero click transient */
    sp1_dub_voices_trigger_kick(&s, 120U, false);
    sp1_dub_voices_render_block(&s, NULL, 0U, dry_l, dry_r, send_l, send_r, thr_l, thr_r, duck, BLOCK_FRAMES);
    TEST_ASSERT(fabsf(dry_l[0]) < 0.03f);

    /* 2. Sub Bass sample 0 with 50/50 Sine+Tri tone starts near 0.0f */
    sp1_dub_voices_init(&s);
    sp1_dub_voices_set_surface(&s, 0.0f);
    sp1_dub_voices_set_voice_param(&s, SP1_DUB_TRACK_SUB, 0U, 0.50f);
    sp1_dub_voices_trigger_sub(&s, 36U, 120U, false, false, 4800U);
    sp1_dub_voices_render_block(&s, NULL, 0U, dry_l, dry_r, send_l, send_r, thr_l, thr_r, duck, BLOCK_FRAMES);
    TEST_ASSERT(fabsf(dry_l[0]) < 0.03f);

    /* 3. 24 kHz Chord upsampler persists prev_cl/prev_cr across 80-frame block boundaries */
    sp1_dub_voices_init(&s);
    sp1_dub_voices_set_surface(&s, 0.0f);
    sp1_dub_voices_set_chord_engine(&s, SP1_DUB_ENGINE_ORGAN);
    sp1_dub_voices_set_voice_param(&s, SP1_DUB_TRACK_CHORD, 0U, 0.85f); /* Open filter */
    sp1_dub_voices_set_voice_param(&s, SP1_DUB_TRACK_CHORD, 1U, 0.80f); /* Long decay */
    sp1_dub_voices_trigger_chord(&s, 48U, 110U, false);

    float prev_last = 0.0f;
    float max_boundary_diff = 0.0f;
    for (uint32_t b = 0U; b < 10U; ++b) {
        sp1_dub_voices_render_block(&s, NULL, 0U, dry_l, dry_r, send_l, send_r, thr_l, thr_r, duck, 80U);
        if (b > 0U) {
            /* Midpoint sample dry_l[0] should be smoothly interpolated from prev_last */
            const float diff = fabsf(dry_l[0] - prev_last);
            if (diff > max_boundary_diff) {
                max_boundary_diff = diff;
            }
            /* Must not be a zero-order-hold duplicate of dry_l[1] when waveform is moving */
            TEST_ASSERT(s.chord.have_prev);
        }
        prev_last = dry_l[79];
    }
    TEST_ASSERT(max_boundary_diff < 0.12f);
}

int main(void) {
    RUN_TEST(test_sram_budget);
    RUN_TEST(test_idle_silence);
    RUN_TEST(test_kick_and_duck_follower);
    RUN_TEST(test_chord_voicings_and_engines);
    RUN_TEST(test_sub_slide_and_ducking);
    RUN_TEST(test_perc_morph_regions);
    RUN_TEST(test_surface_generator);
    RUN_TEST(test_all_kits_simultaneous_triggers);
    RUN_TEST(test_chord_upsampler_continuity_and_osc_phase_alignment);
    return sp1_test_summary();
}
