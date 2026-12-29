#include "dsp/hiphop_voices.h"
#include "hal/hal_audio.h"
#include "test_harness.h"

#include <math.h>
#include <string.h>

static void test_hiphop_voices_sram_and_kits(void) {
    printf("  [SRAM] sp1_hh_synth_t = %zu B\n", sizeof(sp1_hh_synth_t));
    TEST_ASSERT(sizeof(sp1_hh_synth_t) <= 1024U);

    static sp1_hh_synth_t synth;
    sp1_hh_voices_init(&synth);

    float dl[SP1_AUDIO_BLOCK_FRAMES], dr[SP1_AUDIO_BLOCK_FRAMES];
    float sl[SP1_AUDIO_BLOCK_FRAMES], sr[SP1_AUDIO_BLOCK_FRAMES];
    float tl[SP1_AUDIO_BLOCK_FRAMES], tr[SP1_AUDIO_BLOCK_FRAMES];
    float duck[SP1_AUDIO_BLOCK_FRAMES];

    for (uint8_t kit = 0U; kit < SP1_HH_NUM_KITS; ++kit) {
        sp1_hh_voices_load_kit(&synth, kit);
        sp1_seq_trigger_event_t evs[4];
        memset(evs, 0, sizeof(evs));
        for (uint8_t t = 0U; t < SP1_HH_NUM_TRACKS; ++t) {
            evs[t].track = t;
            evs[t].block_offset = t * 8U;
            evs[t].velocity = 110U;
            evs[t].midi_note = 48U;
            evs[t].step_index = (uint8_t)(kit % SP1_HH_VOICING_COUNT);
            evs[t].accent = (t == 0U);
        }

        float peak = 0.0f;
        float max_duck = 0.0f;
        for (uint32_t b = 0U; b < 40U; ++b) {
            sp1_hh_voices_render_block(&synth, (b == 0U) ? evs : NULL, (b == 0U) ? 4U : 0U,
                                       dl, dr, sl, sr, tl, tr, duck, SP1_AUDIO_BLOCK_FRAMES);
            for (uint32_t i = 0U; i < SP1_AUDIO_BLOCK_FRAMES; ++i) {
                TEST_ASSERT(isfinite(dl[i]) && isfinite(dr[i]));
                TEST_ASSERT(isfinite(sl[i]) && isfinite(sr[i]));
                TEST_ASSERT(isfinite(duck[i]));
                if (fabsf(dl[i]) > peak) { peak = fabsf(dl[i]); }
                if (duck[i] > max_duck) { max_duck = duck[i]; }
            }
        }
        TEST_ASSERT(peak > 0.25f);
        TEST_ASSERT(max_duck > 0.50f);
    }
}

static void test_hiphop_kick_808_morph_extends_sustain(void) {
    static sp1_hh_synth_t s_tight, s_808;
    sp1_hh_voices_init(&s_tight);
    sp1_hh_voices_init(&s_808);
    sp1_hh_voices_set_voice_param(&s_tight, SP1_HH_TRACK_KICK, 0U, 0.05f);
    sp1_hh_voices_set_voice_param(&s_808,   SP1_HH_TRACK_KICK, 0U, 0.95f);

    sp1_hh_voices_trigger_track(&s_tight, SP1_HH_TRACK_KICK, 36U, 0U, 1.0f, true);
    sp1_hh_voices_trigger_track(&s_808,   SP1_HH_TRACK_KICK, 36U, 0U, 1.0f, true);

    float dl1[SP1_AUDIO_BLOCK_FRAMES], dr1[SP1_AUDIO_BLOCK_FRAMES];
    float dl2[SP1_AUDIO_BLOCK_FRAMES], dr2[SP1_AUDIO_BLOCK_FRAMES];
    float tail_tight = 0.0f, tail_808 = 0.0f;

    /* Render 180 blocks = 360 ms; 808 tail should remain much stronger than tight kick */
    for (uint32_t b = 0U; b < 180U; ++b) {
        sp1_hh_voices_render_block(&s_tight, NULL, 0U, dl1, dr1, NULL, NULL, NULL, NULL, NULL,
                                   SP1_AUDIO_BLOCK_FRAMES);
        sp1_hh_voices_render_block(&s_808,   NULL, 0U, dl2, dr2, NULL, NULL, NULL, NULL, NULL,
                                   SP1_AUDIO_BLOCK_FRAMES);
        if (b >= 140U) {
            for (uint32_t i = 0U; i < SP1_AUDIO_BLOCK_FRAMES; ++i) {
                tail_tight += fabsf(dl1[i]);
                tail_808 += fabsf(dl2[i]);
            }
        }
    }
    TEST_ASSERT(tail_808 > tail_tight * 3.0f);
}

static void test_hiphop_chord_engines_and_root_bass(void) {
    static sp1_hh_synth_t synth;
    sp1_hh_voices_init(&synth);

    float dl[SP1_AUDIO_BLOCK_FRAMES], dr[SP1_AUDIO_BLOCK_FRAMES];

    for (uint32_t eng = 0U; eng < SP1_HH_ENGINE_COUNT; ++eng) {
        sp1_hh_voices_set_chord_config(&synth, (sp1_hh_chord_engine_t)eng, 0.70f, 0.65f);
        sp1_hh_voices_trigger_track(&synth, SP1_HH_TRACK_CHORD, 50U,
                                    (uint8_t)(eng % SP1_HH_VOICING_COUNT), 0.90f, true);
        float peak_l = 0.0f, peak_r = 0.0f;
        for (uint32_t b = 0U; b < 60U; ++b) {
            sp1_hh_voices_render_block(&synth, NULL, 0U, dl, dr, NULL, NULL, NULL, NULL, NULL,
                                       SP1_AUDIO_BLOCK_FRAMES);
            for (uint32_t i = 0U; i < SP1_AUDIO_BLOCK_FRAMES; ++i) {
                TEST_ASSERT(isfinite(dl[i]) && isfinite(dr[i]));
                if (fabsf(dl[i]) > peak_l) { peak_l = fabsf(dl[i]); }
                if (fabsf(dr[i]) > peak_r) { peak_r = fabsf(dr[i]); }
            }
        }
        TEST_ASSERT(peak_l > 0.12f);
        TEST_ASSERT(peak_r > 0.12f);
    }
}

static void test_hiphop_snare_ghost_velocity_scaling(void) {
    static sp1_hh_synth_t s_ghost, s_accent;
    sp1_hh_voices_init(&s_ghost);
    sp1_hh_voices_init(&s_accent);

    sp1_hh_voices_trigger_track(&s_ghost,  SP1_HH_TRACK_SNARE, 38U, 0U, 0.30f, false);
    sp1_hh_voices_trigger_track(&s_accent, SP1_HH_TRACK_SNARE, 38U, 0U, 1.00f, true);

    float dl1[SP1_AUDIO_BLOCK_FRAMES], dr1[SP1_AUDIO_BLOCK_FRAMES];
    float dl2[SP1_AUDIO_BLOCK_FRAMES], dr2[SP1_AUDIO_BLOCK_FRAMES];
    float p_ghost = 0.0f, p_accent = 0.0f;
    for (uint32_t b = 0U; b < 20U; ++b) {
        sp1_hh_voices_render_block(&s_ghost,  NULL, 0U, dl1, dr1, NULL, NULL, NULL, NULL, NULL,
                                   SP1_AUDIO_BLOCK_FRAMES);
        sp1_hh_voices_render_block(&s_accent, NULL, 0U, dl2, dr2, NULL, NULL, NULL, NULL, NULL,
                                   SP1_AUDIO_BLOCK_FRAMES);
        for (uint32_t i = 0U; i < SP1_AUDIO_BLOCK_FRAMES; ++i) {
            if (fabsf(dl1[i]) > p_ghost) { p_ghost = fabsf(dl1[i]); }
            if (fabsf(dl2[i]) > p_accent) { p_accent = fabsf(dl2[i]); }
        }
    }
    TEST_ASSERT(p_ghost > 0.05f);
    TEST_ASSERT(p_accent > p_ghost * 2.2f);
}

int main(void) {
    RUN_TEST(test_hiphop_voices_sram_and_kits);
    RUN_TEST(test_hiphop_kick_808_morph_extends_sustain);
    RUN_TEST(test_hiphop_chord_engines_and_root_bass);
    RUN_TEST(test_hiphop_snare_ghost_velocity_scaling);
    return sp1_test_summary();
}
