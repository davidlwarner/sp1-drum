#include "core/dub_seq.h"
#include "hal/sp1_hal.h"
#include "hal/sp1_hal_host.h"
#include "test_harness.h"

#include <string.h>

#define BLOCK_FRAMES 96U

static void init_host_hal(void) {
    const sp1_hal_host_config_t cfg = { NULL, NULL, false };
    sp1_hal_host_configure(&cfg);
    (void)sp1_hal_init();
}

static void test_sram_and_kits(void) {
    TEST_ASSERT(sizeof(sp1_dub_seq_t) < 1024U);

    sp1_dub_seq_t seq;
    sp1_dub_seq_init(&seq);
    TEST_ASSERT_EQ_U32(11800U, sp1_dub_seq_get_bpm_x100(&seq));
    TEST_ASSERT_EQ_INT(48, seq.chord_root_midi);
    TEST_ASSERT_EQ_INT(SP1_DUB_GROOVE_SKANK, seq.chord_groove);

    sp1_dub_seq_load_kit(&seq, 1U);
    TEST_ASSERT_EQ_U32(11200U, sp1_dub_seq_get_bpm_x100(&seq));
    TEST_ASSERT_EQ_INT(53, seq.chord_root_midi);
    TEST_ASSERT_EQ_INT(SP1_DUB_GROOVE_SPARSE, seq.chord_groove);

    sp1_dub_seq_load_kit(&seq, 2U);
    TEST_ASSERT_EQ_U32(12200U, sp1_dub_seq_get_bpm_x100(&seq));
    TEST_ASSERT_EQ_INT(57, seq.chord_root_midi);
    TEST_ASSERT_EQ_INT(SP1_DUB_GROOVE_ONE, seq.chord_groove);

    sp1_dub_seq_load_kit(&seq, 3U);
    TEST_ASSERT_EQ_U32(12600U, sp1_dub_seq_get_bpm_x100(&seq));
    TEST_ASSERT_EQ_INT(50, seq.chord_root_midi);
    TEST_ASSERT_EQ_INT(SP1_DUB_GROOVE_EUCLID, seq.chord_groove);
}

static void test_chord_grooves_and_triggers(void) {
    init_host_hal();
    sp1_dub_seq_t seq;
    sp1_dub_seq_init(&seq);
    sp1_dub_seq_set_bpm_x100(&seq, 12000U); /* 1 bar = 2.0 s = 96,000 frames = 1000 blocks */
    sp1_dub_seq_start(&seq);

    uint32_t counts[4] = { 0U, 0U, 0U, 0U };
    sp1_seq_trigger_event_t trigs[SP1_DUB_SEQ_MAX_BLOCK_TRIGGERS];

    for (uint32_t b = 0U; b < 1000U; ++b) {
        const uint32_t n = sp1_dub_seq_process_block(
            &seq, (uint64_t)b * BLOCK_FRAMES, BLOCK_FRAMES, trigs, SP1_DUB_SEQ_MAX_BLOCK_TRIGGERS);
        for (uint32_t i = 0U; i < n; ++i) {
            TEST_ASSERT(trigs[i].track < 4U);
            TEST_ASSERT(trigs[i].block_offset < BLOCK_FRAMES);
            counts[trigs[i].track]++;
            if (trigs[i].track == 2U) {
                /* Sub Bass locked to C1..B2 */
                TEST_ASSERT(trigs[i].midi_note >= 24U && trigs[i].midi_note <= 47U);
            }
        }
    }

    /* Warm Berlin: 4 kicks, 4 skank chords, >= 1 sub, 3 rimshots per bar */
    TEST_ASSERT_EQ_U32(4U, counts[0]);
    TEST_ASSERT_EQ_U32(4U, counts[1]);
    TEST_ASSERT(counts[2] >= 2U);
    TEST_ASSERT_EQ_U32(3U, counts[3]);

    /* HAND groove produces 0 automatic chord triggers */
    sp1_dub_seq_set_chord_groove(&seq, SP1_DUB_GROOVE_HAND);
    sp1_dub_seq_start(&seq);
    uint32_t hand_chords = 0U;
    for (uint32_t b = 0U; b < 1000U; ++b) {
        const uint32_t n = sp1_dub_seq_process_block(
            &seq, (uint64_t)b * BLOCK_FRAMES, BLOCK_FRAMES, trigs, SP1_DUB_SEQ_MAX_BLOCK_TRIGGERS);
        for (uint32_t i = 0U; i < n; ++i) {
            if (trigs[i].track == 1U) {
                hand_chords++;
            }
        }
    }
    TEST_ASSERT_EQ_U32(0U, hand_chords);
    sp1_hal_shutdown();
}

static void test_sub_mutate_regen_and_root_lock(void) {
    sp1_dub_seq_t seq;
    sp1_dub_seq_init(&seq);

    sp1_dub_sub_step_t before[SP1_DUB_SEQ_SUB_STEPS];
    memcpy(before, seq.sub_phrase, sizeof(before));

    sp1_dub_seq_mutate_sub(&seq);
    bool diff = false;
    for (uint32_t i = 0U; i < SP1_DUB_SEQ_SUB_STEPS; ++i) {
        if (before[i].flags != seq.sub_phrase[i].flags ||
            before[i].interval != seq.sub_phrase[i].interval) {
            diff = true;
            break;
        }
    }
    TEST_ASSERT(diff);

    /* Step 0 always stays anchored on regen */
    sp1_dub_seq_regen_sub(&seq);
    TEST_ASSERT((seq.sub_phrase[0].flags & SP1_DUB_SUB_FLAG_ACTIVE) != 0U);
    TEST_ASSERT_EQ_INT(0, seq.sub_phrase[0].interval);

    /* Transposing root clamps safely in [36..72] */
    sp1_dub_seq_set_chord_root(&seq, 48U);
    sp1_dub_seq_transpose_root(&seq, +5);
    TEST_ASSERT_EQ_INT(53, seq.chord_root_midi);
    sp1_dub_seq_transpose_root(&seq, -50);
    TEST_ASSERT_EQ_INT(36, seq.chord_root_midi);
}

static void test_manual_trigger_and_mute(void) {
    init_host_hal();
    sp1_dub_seq_t seq;
    sp1_dub_seq_init(&seq);

    /* Manual trigger fires even when stopped */
    sp1_dub_seq_trigger_manual(&seq, 1U, 55U, 120U, true);
    sp1_seq_trigger_event_t trigs[4];
    const uint32_t n = sp1_dub_seq_process_block(&seq, 0ULL, BLOCK_FRAMES, trigs, 4U);
    TEST_ASSERT_EQ_U32(1U, n);
    TEST_ASSERT_EQ_INT(1, trigs[0].track);
    TEST_ASSERT_EQ_INT(55, trigs[0].midi_note);
    TEST_ASSERT(trigs[0].accent);

    /* Muting Track 0 suppresses kick triggers */
    sp1_dub_seq_set_track_mute(&seq, 0U, true);
    sp1_dub_seq_start(&seq);
    uint32_t kicks = 0U;
    for (uint32_t b = 0U; b < 500U; ++b) {
        const uint32_t m = sp1_dub_seq_process_block(
            &seq, (uint64_t)b * BLOCK_FRAMES, BLOCK_FRAMES, trigs, 4U);
        for (uint32_t i = 0U; i < m; ++i) {
            if (trigs[i].track == 0U) {
                kicks++;
            }
        }
    }
    TEST_ASSERT_EQ_U32(0U, kicks);
    sp1_hal_shutdown();
}

static void test_nudge_and_sub_euclid(void) {
    init_host_hal();
    sp1_dub_seq_t seq;
    sp1_dub_seq_init(&seq);
    sp1_dub_seq_set_bpm_x100(&seq, 12000U);
    sp1_dub_seq_set_track_nudge_ms(&seq, 0U, 20.0f); /* +960 frames = +10 blocks */
    sp1_dub_seq_set_track_pulses(&seq, 2U, 0U);      /* Silence Sub via Mode 3 Euclidean */
    sp1_dub_seq_start(&seq);

    sp1_seq_trigger_event_t trigs[SP1_DUB_SEQ_MAX_BLOCK_TRIGGERS];
    uint64_t first_kick_frame = 0ULL;
    uint32_t sub_hits = 0U;

    for (uint32_t b = 0U; b < 300U; ++b) {
        const uint32_t n = sp1_dub_seq_process_block(
            &seq, (uint64_t)b * BLOCK_FRAMES, BLOCK_FRAMES, trigs, SP1_DUB_SEQ_MAX_BLOCK_TRIGGERS);
        for (uint32_t i = 0U; i < n; ++i) {
            if (trigs[i].track == 0U && first_kick_frame == 0ULL) {
                first_kick_frame = trigs[i].sample_frame;
            }
            if (trigs[i].track == 2U) {
                sub_hits++;
            }
        }
    }
    TEST_ASSERT(first_kick_frame >= 900ULL && first_kick_frame <= 1020ULL);
    TEST_ASSERT_EQ_U32(0U, sub_hits);
    sp1_hal_shutdown();
}

int main(void) {
    RUN_TEST(test_sram_and_kits);
    RUN_TEST(test_chord_grooves_and_triggers);
    RUN_TEST(test_sub_mutate_regen_and_root_lock);
    RUN_TEST(test_manual_trigger_and_mute);
    RUN_TEST(test_nudge_and_sub_euclid);
    return sp1_test_summary();
}
