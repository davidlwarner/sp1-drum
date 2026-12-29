#include "core/hiphop_seq.h"
#include "hal/sp1_hal.h"
#include "hal/sp1_hal_host.h"
#include "test_harness.h"

#include <string.h>

static void test_hiphop_seq_4bar_progression_and_kits(void) {
    const sp1_hal_host_config_t cfg = { NULL, NULL, false };
    sp1_hal_host_configure(&cfg);
    TEST_ASSERT_EQ_INT(0, sp1_hal_init());

    static sp1_hh_seq_t seq;
    sp1_hh_seq_init(&seq);
    sp1_hh_seq_load_kit(&seq, 1U); /* Dilla Donuts: ii-V-I-vi, 86 BPM, 64% swing */
    sp1_hh_seq_start(&seq);

    uint32_t track_hits[SP1_HH_SEQ_NUM_TRACKS] = { 0U, 0U, 0U, 0U };
    uint8_t seen_bars_mask = 0U;

    /* Run 6 seconds (3000 blocks of 96 frames @ 48 kHz -> >2 full bars at 86 BPM, ~11.2 s for 4 bars) */
    for (uint32_t b = 0U; b < 6000U; ++b) {
        sp1_seq_trigger_event_t evs[SP1_HH_SEQ_MAX_BLOCK_TRIGGERS];
        const uint32_t n = sp1_hh_seq_process_block(&seq,
                                                    (uint64_t)b * 96U,
                                                    96U,
                                                    evs,
                                                    SP1_HH_SEQ_MAX_BLOCK_TRIGGERS);
        seen_bars_mask |= (uint8_t)(1U << (seq.active_chord_bar & 3U));
        for (uint32_t i = 0U; i < n; ++i) {
            TEST_ASSERT(evs[i].track < SP1_HH_SEQ_NUM_TRACKS);
            track_hits[evs[i].track]++;
        }
    }

    /* All 4 tracks should fire and all 4 progression bars (0..3) should be visited */
    TEST_ASSERT(track_hits[SP1_HH_TRACK_KICK] >= 8U);
    TEST_ASSERT(track_hits[SP1_HH_TRACK_SNARE] >= 8U);
    TEST_ASSERT(track_hits[SP1_HH_TRACK_HAT] >= 16U);
    TEST_ASSERT(track_hits[SP1_HH_TRACK_CHORD] >= 4U);
    TEST_ASSERT_EQ_U32(0x0FU, seen_bars_mask);

    sp1_hh_seq_stop(&seq);
    sp1_hal_shutdown();
}

static void test_hiphop_seq_dilla_nudge_and_drum_drop(void) {
    const sp1_hal_host_config_t cfg = { NULL, NULL, false };
    sp1_hal_host_configure(&cfg);
    TEST_ASSERT_EQ_INT(0, sp1_hal_init());

    static sp1_hh_seq_t seq;
    sp1_hh_seq_init(&seq);
    sp1_hh_seq_set_bpm_x100(&seq, 12000U);
    sp1_hh_seq_set_swing(&seq, 0.50f);
    sp1_hh_seq_set_track_nudge_ms(&seq, SP1_HH_TRACK_KICK, -20.0f);
    sp1_hh_seq_set_track_nudge_ms(&seq, SP1_HH_TRACK_CHORD, 20.0f);
    sp1_hh_seq_start(&seq);

    uint64_t first_kick = 0U;
    uint64_t first_chord = 0U;
    for (uint32_t b = 0U; b < 80U; ++b) {
        sp1_seq_trigger_event_t evs[SP1_HH_SEQ_MAX_BLOCK_TRIGGERS];
        const uint32_t n = sp1_hh_seq_process_block(&seq, (uint64_t)b * 96U, 96U,
                                                    evs, SP1_HH_SEQ_MAX_BLOCK_TRIGGERS);
        for (uint32_t i = 0U; i < n; ++i) {
            if (evs[i].track == SP1_HH_TRACK_KICK && first_kick == 0U) {
                first_kick = evs[i].sample_frame;
            }
            if (evs[i].track == SP1_HH_TRACK_CHORD && first_chord == 0U) {
                first_chord = evs[i].sample_frame;
            }
        }
    }
    /* Both fire on step 0, so -20 ms kick vs +20 ms chord should differ by ~40 ms = 1920 frames */
    TEST_ASSERT(first_kick > 0U && first_chord > first_kick);
    const uint64_t diff = first_chord - first_kick;
    TEST_ASSERT(diff >= 1800U && diff <= 2040U);

    /* Engage Drum Drop -> T1..T3 silent while T4 chords keep firing */
    sp1_hh_seq_set_drum_drop(&seq, true);
    uint32_t drum_hits = 0U, chord_hits = 0U;
    for (uint32_t b = 120U; b < 1200U; ++b) {
        sp1_seq_trigger_event_t evs[SP1_HH_SEQ_MAX_BLOCK_TRIGGERS];
        const uint32_t n = sp1_hh_seq_process_block(&seq, (uint64_t)b * 96U, 96U,
                                                    evs, SP1_HH_SEQ_MAX_BLOCK_TRIGGERS);
        for (uint32_t i = 0U; i < n; ++i) {
            if (evs[i].track < SP1_HH_TRACK_CHORD) { drum_hits++; }
            else { chord_hits++; }
        }
    }
    TEST_ASSERT_EQ_U32(0U, drum_hits);
    TEST_ASSERT(chord_hits >= 2U);

    sp1_hh_seq_stop(&seq);
    sp1_hal_shutdown();
}

static void test_hiphop_seq_mpc_chord_chop_pads(void) {
    const sp1_hal_host_config_t cfg = { NULL, NULL, false };
    sp1_hal_host_configure(&cfg);
    TEST_ASSERT_EQ_INT(0, sp1_hal_init());

    static sp1_hh_seq_t seq;
    sp1_hh_seq_init(&seq);
    sp1_hh_seq_set_progression(&seq, SP1_HH_PROG_DILLA_2516);
    sp1_hh_seq_set_key_root(&seq, 48U); /* C3 -> Dm9(50), G9(55), Cmaj9(48), Am9(57) */

    const uint8_t expected_roots[4] = { 50U, 55U, 48U, 57U };
    for (uint8_t slot = 0U; slot < 4U; ++slot) {
        sp1_hh_seq_trigger_chord_slot(&seq, slot, 120U);
        sp1_seq_trigger_event_t evs[8];
        const uint32_t n = sp1_hh_seq_process_block(&seq, (uint64_t)slot * 96U, 96U, evs, 8U);
        TEST_ASSERT_EQ_U32(1U, n);
        TEST_ASSERT_EQ_U32(SP1_HH_TRACK_CHORD, evs[0].track);
        TEST_ASSERT_EQ_U32(expected_roots[slot], evs[0].midi_note);
    }

    sp1_hal_shutdown();
}

static void test_hiphop_seq_external_midi_start_stop_and_step_clamp(void) {
    const sp1_hal_host_config_t cfg = { NULL, NULL, false };
    sp1_hal_host_configure(&cfg);
    TEST_ASSERT_EQ_INT(0, sp1_hal_init());

    static sp1_hh_seq_t seq;
    sp1_hh_seq_init(&seq);

    /* Shortening track length clamps current_step immediately */
    seq.tracks[0].current_step = 13U;
    sp1_hh_seq_set_track_steps(&seq, 0U, 8U);
    TEST_ASSERT(seq.tracks[0].current_step < 8U);
    sp1_hh_seq_set_track_steps(&seq, 0U, 16U);

    /* External MIDI Start (0xFA) + ticks advances sequencer, then Stop (0xFC) clears pending & notes */
    sp1_midi_msg_t start_msg = { .timestamp_us = 0U, .status = SP1_MIDI_STATUS_START, .data1 = 0U, .data2 = 0U, .length = 1U };
    sp1_midi_msg_t tick_msg  = { .timestamp_us = 0U, .status = SP1_MIDI_STATUS_CLOCK, .data1 = 0U, .data2 = 0U, .length = 1U };
    sp1_midi_msg_t stop_msg  = { .timestamp_us = 0U, .status = SP1_MIDI_STATUS_STOP,  .data1 = 0U, .data2 = 0U, .length = 1U };

    sp1_hal_host_inject_rx_midi(&start_msg);
    for (uint32_t i = 0U; i < 12U; ++i) {
        sp1_hal_host_inject_rx_midi(&tick_msg);
        sp1_seq_trigger_event_t evs[SP1_HH_SEQ_MAX_BLOCK_TRIGGERS];
        (void)sp1_hh_seq_process_block(&seq, (uint64_t)i * 96U, 96U, evs, SP1_HH_SEQ_MAX_BLOCK_TRIGGERS);
    }
    TEST_ASSERT(seq.global_16th >= 1U);

    /* Inject external Stop -> pending_q cleared and active MIDI notes flushed */
    sp1_hal_host_inject_rx_midi(&stop_msg);
    sp1_seq_trigger_event_t evs[SP1_HH_SEQ_MAX_BLOCK_TRIGGERS];
    (void)sp1_hh_seq_process_block(&seq, 12ULL * 96U, 96U, evs, SP1_HH_SEQ_MAX_BLOCK_TRIGGERS);
    TEST_ASSERT_EQ_U32(0U, seq.pending_count);
    for (uint8_t t = 0U; t < SP1_HH_SEQ_NUM_TRACKS; ++t) {
        TEST_ASSERT(!seq.midi_active[t].active);
    }

    /* Inject fresh external Start -> resets global_16th, active_chord_bar, and track steps to 0 */
    sp1_hal_host_inject_rx_midi(&start_msg);
    (void)sp1_hh_seq_process_block(&seq, 13ULL * 96U, 96U, evs, SP1_HH_SEQ_MAX_BLOCK_TRIGGERS);
    TEST_ASSERT_EQ_U32(0U, seq.global_16th);
    TEST_ASSERT_EQ_U32(0U, seq.active_chord_bar);
    for (uint8_t t = 0U; t < SP1_HH_SEQ_NUM_TRACKS; ++t) {
        TEST_ASSERT_EQ_U32(0U, seq.tracks[t].current_step);
    }

    sp1_hal_shutdown();
}

int main(void) {
    RUN_TEST(test_hiphop_seq_4bar_progression_and_kits);
    RUN_TEST(test_hiphop_seq_dilla_nudge_and_drum_drop);
    RUN_TEST(test_hiphop_seq_mpc_chord_chop_pads);
    RUN_TEST(test_hiphop_seq_external_midi_start_stop_and_step_clamp);
    return sp1_test_summary();
}
