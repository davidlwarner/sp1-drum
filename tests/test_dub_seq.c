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
    TEST_ASSERT(sizeof(sp1_dub_seq_t) < 2048U);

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
    /* With SP1_DUB_SEQ_LOOKAHEAD_FRAMES (1680) + 20 ms (+960), first kick lands ~2640 */
    TEST_ASSERT(first_kick_frame >= (SP1_DUB_SEQ_LOOKAHEAD_FRAMES + 900ULL) &&
                first_kick_frame <= (SP1_DUB_SEQ_LOOKAHEAD_FRAMES + 1020ULL));
    TEST_ASSERT_EQ_U32(0U, sub_hits);
    sp1_hal_shutdown();
}

static void test_negative_nudge_sorted_swing_prob_and_midi_note_off(void) {
    init_host_hal();
    sp1_dub_seq_t seq;
    sp1_dub_seq_init(&seq);
    sp1_dub_seq_set_bpm_x100(&seq, 12000U); /* 16th = 6000 frames */
    sp1_dub_seq_set_track_nudge_ms(&seq, 0U, -20.0f); /* Kick -960 frames ahead */
    sp1_dub_seq_set_track_nudge_ms(&seq, 3U, 0.0f);   /* Perc straight */
    sp1_dub_seq_set_track_pulses(&seq, 3U, 16U);      /* Perc on every 16th */
    sp1_dub_seq_set_swing(&seq, 0.66f);               /* True 2:1 triplet swing (~66%) */
    sp1_dub_seq_start(&seq);

    sp1_seq_trigger_event_t trigs[SP1_DUB_SEQ_MAX_BLOCK_TRIGGERS];
    uint64_t kick0 = UINT64_MAX;
    uint64_t perc0 = UINT64_MAX;
    uint64_t perc1 = UINT64_MAX;
    bool saw_midi_active = false;
    bool saw_midi_note_off = false;

    for (uint32_t b = 0U; b < 300U; ++b) {
        const uint32_t n = sp1_dub_seq_process_block(
            &seq, (uint64_t)b * BLOCK_FRAMES, BLOCK_FRAMES, trigs, SP1_DUB_SEQ_MAX_BLOCK_TRIGGERS);
        /* Strictly sorted by block_offset */
        for (uint32_t i = 1U; i < n; ++i) {
            TEST_ASSERT(trigs[i].block_offset >= trigs[i - 1U].block_offset);
        }
        for (uint32_t i = 0U; i < n; ++i) {
            if (trigs[i].track == 0U && kick0 == UINT64_MAX) {
                kick0 = trigs[i].sample_frame;
            }
            if (trigs[i].track == 3U) {
                if (perc0 == UINT64_MAX) {
                    perc0 = trigs[i].sample_frame;
                } else if (perc1 == UINT64_MAX) {
                    perc1 = trigs[i].sample_frame;
                }
            }
        }
        if (seq.midi_active[0].active) {
            saw_midi_active = true;
        } else if (saw_midi_active) {
            saw_midi_note_off = true;
        }
    }

    /* Negative nudge pulls Kick ~960 frames ahead of straight Perc step 0 */
    TEST_ASSERT(kick0 < perc0);
    const uint64_t lead = perc0 - kick0;
    TEST_ASSERT(lead >= 900ULL && lead <= 1020ULL);

    /* True 66% triplet swing: odd 16th at 6000 + 0.16 * 12000 = 7920 frames (~66% of 12000) */
    const uint64_t swing_dt = perc1 - perc0;
    TEST_ASSERT(swing_dt >= 7800ULL && swing_dt <= 8040ULL);

    /* MIDI Note On was followed by scheduled Note Off */
    TEST_ASSERT(saw_midi_active);
    TEST_ASSERT(saw_midi_note_off);

    /* Stop flushes any active MIDI notes */
    sp1_dub_seq_trigger_manual(&seq, 1U, 48U, 110U, false);
    (void)sp1_dub_seq_process_block(&seq, 300ULL * BLOCK_FRAMES, BLOCK_FRAMES, trigs, SP1_DUB_SEQ_MAX_BLOCK_TRIGGERS);
    TEST_ASSERT(seq.midi_active[1].active);
    sp1_dub_seq_stop(&seq);
    TEST_ASSERT(!seq.midi_active[1].active);

    /* 0% probability must never fire across hundreds of steps */
    sp1_dub_seq_init(&seq);
    sp1_dub_seq_set_bpm_x100(&seq, 18000U);
    sp1_dub_seq_set_track_pulses(&seq, 0U, 16U);
    sp1_dub_seq_set_track_prob(&seq, 0U, 0.0f);
    sp1_dub_seq_start(&seq);
    uint32_t zero_prob_kicks = 0U;
    for (uint32_t b = 0U; b < 2000U; ++b) {
        const uint32_t n = sp1_dub_seq_process_block(
            &seq, (uint64_t)b * BLOCK_FRAMES, BLOCK_FRAMES, trigs, SP1_DUB_SEQ_MAX_BLOCK_TRIGGERS);
        for (uint32_t i = 0U; i < n; ++i) {
            if (trigs[i].track == 0U) {
                zero_prob_kicks++;
            }
        }
    }
    TEST_ASSERT_EQ_U32(0U, zero_prob_kicks);
    sp1_hal_shutdown();
}

static void test_deferred_midi_clock_and_ext_stop_cleanup(void) {
    init_host_hal();
    sp1_dub_seq_t seq;
    sp1_dub_seq_init(&seq);
    TEST_ASSERT(seq.clock.defer_midi_tx);
    sp1_dub_seq_set_bpm_x100(&seq, 12000U);
    sp1_dub_seq_start(&seq);

    sp1_seq_trigger_event_t trigs[SP1_DUB_SEQ_MAX_BLOCK_TRIGGERS];

    /* Block 0 [0..96): Start (0xFA) and tick 0 (0xF8) must be deferred to frame 1680, not sent early */
    uint32_t n = sp1_dub_seq_process_block(&seq, 0ULL, BLOCK_FRAMES, trigs, SP1_DUB_SEQ_MAX_BLOCK_TRIGGERS);
    TEST_ASSERT_EQ_U32(0U, n);
    TEST_ASSERT(seq.midi_clk_count >= 2U);
    TEST_ASSERT_EQ_U32(SP1_MIDI_STATUS_START, seq.midi_clk_q[0].status);
    TEST_ASSERT(seq.midi_clk_q[0].sample_frame == (uint64_t)SP1_DUB_SEQ_LOOKAHEAD_FRAMES);

    /* Advance past lookahead frame 1680: deferred Start/Clock drain together with straight-grid triggers */
    bool fired_at_grid = false;
    for (uint32_t b = 1U; b < 25U; ++b) {
        n = sp1_dub_seq_process_block(
            &seq, (uint64_t)b * BLOCK_FRAMES, BLOCK_FRAMES, trigs, SP1_DUB_SEQ_MAX_BLOCK_TRIGGERS);
        if (n > 0U) {
            fired_at_grid = true;
            /* Once block_end > 1680, the Start (0xFA) event has drained */
            for (uint8_t k = 0U; k < seq.midi_clk_count; ++k) {
                TEST_ASSERT(seq.midi_clk_q[k].status != SP1_MIDI_STATUS_START);
            }
            break;
        }
    }
    TEST_ASSERT(fired_at_grid);

    /* Queue active MIDI note and pending lookahead triggers, then inject external MIDI Stop (0xFC) */
    sp1_dub_seq_trigger_manual(&seq, 1U, 48U, 112U, false);
    (void)sp1_dub_seq_process_block(&seq, 25ULL * BLOCK_FRAMES, BLOCK_FRAMES, trigs, SP1_DUB_SEQ_MAX_BLOCK_TRIGGERS);
    TEST_ASSERT(seq.midi_active[1].active);

    /* UMP 32-bit System Real-Time Stop (0xFC): mt=0x1, status=0xFC */
    sp1_hal_midi_on_rx_ump32(0x10FC0000U);
    n = sp1_dub_seq_process_block(&seq, 26ULL * BLOCK_FRAMES, BLOCK_FRAMES, trigs, SP1_DUB_SEQ_MAX_BLOCK_TRIGGERS);
    TEST_ASSERT_EQ_U32(0U, n);
    TEST_ASSERT_EQ_U32(0U, seq.pending_count);
    TEST_ASSERT_EQ_U32(0U, seq.midi_clk_count);
    TEST_ASSERT(!seq.midi_active[1].active);

    sp1_hal_shutdown();
}

int main(void) {
    RUN_TEST(test_sram_and_kits);
    RUN_TEST(test_chord_grooves_and_triggers);
    RUN_TEST(test_sub_mutate_regen_and_root_lock);
    RUN_TEST(test_manual_trigger_and_mute);
    RUN_TEST(test_nudge_and_sub_euclid);
    RUN_TEST(test_negative_nudge_sorted_swing_prob_and_midi_note_off);
    RUN_TEST(test_deferred_midi_clock_and_ext_stop_cleanup);
    return sp1_test_summary();
}
