#include "test_harness.h"

#include "core/bass303_seq.h"
#include "core/sequencer.h"
#include "core/ui_mapper.h"
#include "dsp/drum_voices.h"
#include "hal/sp1_hal.h"
#include "hal/sp1_hal_host.h"

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

static bool note_in_scale(uint8_t note, uint8_t root, uint8_t scale_idx) {
    static const uint16_t k_scale_bitmasks[SP1_BASS_NUM_SCALES] = {
        (1U << 0) | (1U << 3) | (1U << 5) | (1U << 7) | (1U << 10),
        (1U << 0) | (1U << 2) | (1U << 3) | (1U << 5) | (1U << 7) | (1U << 8) | (1U << 10),
        (1U << 0) | (1U << 1) | (1U << 3) | (1U << 5) | (1U << 7) | (1U << 8) | (1U << 10),
        (1U << 0) | (1U << 2) | (1U << 3) | (1U << 5) | (1U << 7) | (1U << 9) | (1U << 10),
        (1U << 0) | (1U << 7) | (1U << 10),
        0x0FFFU,
    };
    const int32_t diff = ((int32_t)note - (int32_t)root) % 12;
    const uint8_t semi = (uint8_t)((diff < 0) ? (diff + 12) : diff);
    return ((k_scale_bitmasks[scale_idx] & (1U << semi)) != 0U);
}

/* 1. Verify scale quantization across all 6 scales and 12 roots, plus seed determinism & mutate. */
static void test_bass303_scales_and_mutate(void) {
    sp1_bass303_seq_t b;
    sp1_bass303_seq_init(&b);
    sp1_bass303_seq_set_octave_spread(&b, 0.85f);
    sp1_bass303_seq_set_density(&b, 0.70f);

    for (uint8_t sc = 0U; sc < SP1_BASS_NUM_SCALES; ++sc) {
        sp1_bass303_seq_set_scale(&b, sc);
        for (uint8_t root = SP1_BASS_ROOT_MIN; root < SP1_BASS_ROOT_MIN + 12U; ++root) {
            sp1_bass303_seq_set_root(&b, root);
            for (uint8_t st = 0U; st < SP1_BASS_MAX_STEPS; ++st) {
                sp1_bass303_note_t n = { 0 };
                sp1_bass303_seq_resolve_step(&b, st, &n);
                TEST_ASSERT(n.midi_note >= SP1_BASS_NOTE_MIN);
                TEST_ASSERT(n.midi_note <= SP1_BASS_NOTE_MAX);
                TEST_ASSERT(note_in_scale(n.midi_note, root, sc));
            }
        }
    }

    /* Seed determinism */
    sp1_bass303_seq_t a1, a2;
    sp1_bass303_seq_init(&a1);
    sp1_bass303_seq_init(&a2);
    sp1_bass303_seq_regenerate_with_seed(&a1, 0xCAFEBABEU);
    sp1_bass303_seq_regenerate_with_seed(&a2, 0xCAFEBABEU);
    for (uint8_t st = 0U; st < SP1_BASS_MAX_STEPS; ++st) {
        sp1_bass303_note_t n1, n2;
        sp1_bass303_seq_resolve_step(&a1, st, &n1);
        sp1_bass303_seq_resolve_step(&a2, st, &n2);
        TEST_ASSERT_EQ_U32(n1.midi_note, n2.midi_note);
        TEST_ASSERT_EQ_INT((int)n1.accent, (int)n2.accent);
        TEST_ASSERT_EQ_INT((int)n1.slide, (int)n2.slide);
    }

    /* Mutate preserves step 0 root anchor while changing non-zero steps */
    sp1_bass303_seq_set_scale(&a1, SP1_BASS_SCALE_PHRYGIAN);
    sp1_bass303_seq_set_root(&a1, 33U);
    sp1_bass303_seq_set_octave_spread(&a1, 0.0f);
    sp1_bass303_note_t before0, after0;
    sp1_bass303_seq_resolve_step(&a1, 0U, &before0);
    uint8_t changed_steps = 0U;
    sp1_bass303_step_t snapshot[SP1_BASS_MAX_STEPS];
    memcpy(snapshot, a1.steps, sizeof(snapshot));
    sp1_bass303_seq_mutate(&a1);
    sp1_bass303_seq_resolve_step(&a1, 0U, &after0);
    TEST_ASSERT_EQ_U32(33U, before0.midi_note);
    TEST_ASSERT_EQ_U32(33U, after0.midi_note);
    for (uint8_t st = 1U; st < SP1_BASS_MAX_STEPS; ++st) {
        if (memcmp(&snapshot[st], &a1.steps[st], sizeof(sp1_bass303_step_t)) != 0) {
            changed_steps++;
        }
    }
    TEST_ASSERT(changed_steps >= 1U && changed_steps <= 2U);
}

/* 2. Verify Channel 2 melodic MIDI output, legato slide overlap, and stop Note-Off flush. */
static void test_bass303_midi_channel2_and_legato(void) {
    const sp1_hal_host_config_t cfg = { NULL, NULL, false };
    sp1_hal_host_configure(&cfg);
    TEST_ASSERT_EQ_INT(0, sp1_hal_init());

    sp1_sequencer_t seq;
    sp1_seq_init(&seq);
    sp1_seq_set_bpm(&seq, 120.0f);
    /* Mute drums so we inspect Track 4 MIDI cleanly */
    sp1_seq_set_track_mute(&seq, 0U, true);
    sp1_seq_set_track_mute(&seq, 1U, true);
    sp1_seq_set_track_mute(&seq, 2U, true);
    sp1_seq_set_track_pattern(&seq, 3U, 16U, 16U, 0U);
    sp1_seq_bass_set_density(&seq, 1.0f); /* Maximize slides & accents */
    sp1_seq_bass_set_scale(&seq, SP1_BASS_SCALE_PHRYGIAN);
    sp1_seq_bass_set_root(&seq, 33U);
    sp1_seq_start(&seq);

    sp1_seq_trigger_event_t trigs[SP1_SEQ_MAX_BLOCK_TRIGGERS];
    uint32_t bass_trigs = 0U;
    uint32_t slide_trigs = 0U;
    uint32_t accent_trigs = 0U;
    uint8_t distinct_notes[128];
    memset(distinct_notes, 0, sizeof(distinct_notes));
    uint32_t unique_count = 0U;

    uint64_t frame = 0ULL;
    for (uint32_t b = 0U; b < 500U; ++b) {
        const uint32_t n = sp1_seq_process_block(&seq, frame, 96U, trigs, SP1_SEQ_MAX_BLOCK_TRIGGERS);
        for (uint32_t i = 0U; i < n; ++i) {
            TEST_ASSERT_EQ_U32(SP1_SEQ_TRACK_BASS, trigs[i].track);
            TEST_ASSERT(trigs[i].midi_note >= SP1_BASS_NOTE_MIN);
            TEST_ASSERT(trigs[i].midi_note <= SP1_BASS_NOTE_MAX);
            TEST_ASSERT(trigs[i].gate_frames >= 96U);
            if (!distinct_notes[trigs[i].midi_note]) {
                distinct_notes[trigs[i].midi_note] = 1U;
                unique_count++;
            }
            if (trigs[i].slide) {
                slide_trigs++;
            }
            if (trigs[i].accent) {
                accent_trigs++;
            }
            bass_trigs++;
        }
        sp1_hal_service_background();
        frame += 96ULL;
    }

    TEST_ASSERT(bass_trigs >= 8U);
    TEST_ASSERT(unique_count >= 2U);
    TEST_ASSERT(slide_trigs >= 1U);
    TEST_ASSERT(accent_trigs >= 1U);

    /* Stop flushes any active Channel 2 MIDI note */
    sp1_seq_stop(&seq);
    sp1_hal_service_background();
    TEST_ASSERT(!seq.tracks[SP1_SEQ_TRACK_BASS].midi_note_active);

    sp1_hal_host_stats_t stats;
    sp1_hal_host_get_stats(&stats);
    TEST_ASSERT(stats.midi_tx_note_on_count >= 8U);
    TEST_ASSERT(stats.midi_tx_note_off_count >= 8U);

    sp1_hal_shutdown();
}

/* 3. Verify 303 DSP stability, Saw/Square blend, Slide glide, Accent boost, anti-click, and Kick duck. */
static void test_bass303_dsp_sound_and_stability(void) {
    sp1_drum_synth_t synth;
    sp1_drum_voices_init(&synth);

    /* Extreme stress: max Cutoff, max Resonance, max EnvMod, max Overdrive, Square wave */
    sp1_drum_voices_set_voice_param(&synth, 3U, 0U, 1.0f);
    sp1_drum_voices_set_voice_param(&synth, 3U, 1U, 1.0f);
    sp1_drum_voices_set_voice_param(&synth, 3U, 2U, 1.0f);
    sp1_drum_voices_set_voice_param(&synth, 3U, 3U, 0.2f);
    sp1_drum_voices_set_bass_extra(&synth, 1.0f, 1.0f, 1.0f);

    float ml[96], mr[96], sl[96], sr[96];
    sp1_drum_voices_trigger_bass(&synth, 33U, 120U, true, false, 9600U);

    float max_abs = 0.0f;
    float prev_sample = 0.0f;
    float max_attack_delta = 0.0f;

    for (uint32_t b = 0U; b < 40U; ++b) {
        if (b == 10U) {
            /* Slide up +1 octave smoothly */
            sp1_drum_voices_trigger_bass(&synth, 45U, 120U, true, true, 9600U);
            TEST_ASSERT(synth.bass.current_freq_hz < 109.0f); /* Gliding, not snapped! */
            TEST_ASSERT(synth.bass.target_freq_hz > 109.0f);
        }
        sp1_drum_voices_render_block(&synth, NULL, 0U, ml, mr, sl, sr, 96U);
        for (uint32_t i = 0U; i < 96U; ++i) {
            TEST_ASSERT(!isnan(ml[i]) && !isinf(ml[i]));
            TEST_ASSERT(!isnan(mr[i]) && !isinf(mr[i]));
            const float a = fabsf(ml[i]);
            if (a > max_abs) {
                max_abs = a;
            }
            if (b == 0U && i < 16U) {
                const float d = fabsf(ml[i] - prev_sample);
                if (d > max_attack_delta) {
                    max_attack_delta = d;
                }
            }
            prev_sample = ml[i];
        }
    }
    TEST_ASSERT(max_abs > 0.10f && max_abs < 2.5f);
    TEST_ASSERT(max_attack_delta < 0.35f); /* Smooth anti-click attack */
    /* After 30 blocks (~60 ms) of sliding, pitch should have moved substantially toward 110 Hz */
    TEST_ASSERT(synth.bass.current_freq_hz > 85.0f);

    /* Transport stop release fades cleanly to inactive */
    sp1_drum_voices_release_bass(&synth);
    for (uint32_t b = 0U; b < 80U; ++b) {
        sp1_drum_voices_render_block(&synth, NULL, 0U, ml, mr, sl, sr, 96U);
    }
    TEST_ASSERT(!synth.bass.active);

    /* Kick side-chain ducking reduces 303 bass level when Kick fires */
    sp1_drum_voices_init(&synth);
    sp1_drum_voices_set_track_mix(&synth, 0U, 0.0f, 0.5f, 0.0f, 0.5f); /* Mute kick audio out */
    sp1_drum_voices_trigger_bass(&synth, 33U, 100U, false, false, 12000U);
    float rms_unducked = 0.0f;
    for (uint32_t b = 0U; b < 10U; ++b) {
        sp1_drum_voices_render_block(&synth, NULL, 0U, ml, mr, sl, sr, 96U);
        if (b >= 5U) {
            for (uint32_t i = 0U; i < 96U; ++i) {
                rms_unducked += ml[i] * ml[i];
            }
        }
    }

    sp1_drum_voices_init(&synth);
    sp1_drum_voices_set_track_mix(&synth, 0U, 0.0f, 0.5f, 0.0f, 0.5f); /* Mute kick audio out */
    sp1_drum_voices_trigger_bass(&synth, 33U, 100U, false, false, 12000U);
    sp1_drum_voices_trigger(&synth, 0U, 120U, true); /* Trigger Kick -> sets bass.kick_duck_env */
    TEST_ASSERT(synth.bass.kick_duck_env > 0.70f);
    float rms_ducked = 0.0f;
    for (uint32_t b = 0U; b < 10U; ++b) {
        sp1_drum_voices_render_block(&synth, NULL, 0U, ml, mr, sl, sr, 96U);
        if (b >= 5U) {
            for (uint32_t i = 0U; i < 96U; ++i) {
                rms_ducked += ml[i] * ml[i];
            }
        }
    }
    TEST_ASSERT(rms_unducked > 0.01f);
    TEST_ASSERT(rms_ducked < (rms_unducked * 0.80f));
}

/* 4. Verify Mode 5 (Acid Mode) UI cycle, Side LEDs 1+4, faders, chords, taps, and Mode 3 mirror. */
static void test_ui_mode5_acid_controls_and_leds(void) {
    sp1_sequencer_t seq;
    sp1_ui_mapper_t ui;
    sp1_seq_init(&seq);
    sp1_ui_mapper_init(&ui);

    sp1_controls_snapshot_t snap;
    memset(&snap, 0, sizeof(snap));
    for (uint8_t f = 0U; f < SP1_NUM_FADERS; ++f) {
        snap.fader_raw[f] = 2040U;
        snap.fader_norm[f] = 0.5f;
    }

    /* Cycle Function short-press 5 times: 0 -> 1 -> 2 -> 3 -> 4 -> 0 */
    for (uint8_t step = 0U; step < 5U; ++step) {
        TEST_ASSERT_EQ_U32(step, (uint32_t)sp1_ui_mapper_get_mode(&ui));
        snap.buttons_down = SP1_BTN_BIT(SP1_BTN_FN);
        snap.buttons_pressed = SP1_BTN_BIT(SP1_BTN_FN);
        snap.buttons_released = 0U;
        sp1_ui_mapper_update(&ui, &seq, &snap);

        snap.buttons_down = 0U;
        snap.buttons_pressed = 0U;
        snap.buttons_released = SP1_BTN_BIT(SP1_BTN_FN);
        sp1_ui_mapper_update(&ui, &seq, &snap);
    }
    TEST_ASSERT_EQ_U32((uint32_t)SP1_UI_MODE_PATTERN, (uint32_t)sp1_ui_mapper_get_mode(&ui));

    /* Jump to Mode 5 (Acid Mode) and verify Side LEDs 1+4 on Mode Toast & Resting State */
    snap.buttons_down = 0U;
    snap.buttons_pressed = 0U;
    snap.buttons_released = 0U;
    sp1_ui_mapper_set_mode(&ui, &seq, &snap, SP1_UI_MODE_ACID);

    sp1_led_frame_t frame;
    sp1_ui_mapper_render_leds(&ui, &seq, 20U, &frame);
    TEST_ASSERT_EQ_U32(255U, frame.play[0]);
    TEST_ASSERT_EQ_U32(0U, frame.play[1]);
    TEST_ASSERT_EQ_U32(0U, frame.play[2]);
    TEST_ASSERT_EQ_U32(255U, frame.play[3]);

    /* Expire mode toast + battery toast -> Stopped Resting State shows Side LEDs 1+4 at 48 */
    for (uint32_t i = 0U; i < 200U; ++i) {
        sp1_ui_mapper_render_leds(&ui, &seq, 20U, &frame);
    }
    TEST_ASSERT_EQ_U32(SP1_UI_LED_SIDE_REST_MODE, frame.play[0]);
    TEST_ASSERT_EQ_U32(0U, frame.play[1]);
    TEST_ASSERT_EQ_U32(0U, frame.play[2]);
    TEST_ASSERT_EQ_U32(SP1_UI_LED_SIDE_REST_MODE, frame.play[3]);

    /* Unshifted F1..F4 in Mode 5 drive 303 Cutoff, Res, EnvMod, Decay & mirror Mode 3 */
    snap.fader_raw[0] = 3264U; snap.fader_norm[0] = 0.80f;
    snap.fader_raw[1] = 3672U; snap.fader_norm[1] = 0.90f;
    snap.fader_raw[2] = 2856U; snap.fader_norm[2] = 0.70f;
    snap.fader_raw[3] = 1224U; snap.fader_norm[3] = 0.30f;
    sp1_ui_mapper_update(&ui, &seq, &snap);
    const sp1_ui_dsp_params_t *dsp = sp1_ui_mapper_get_dsp_params(&ui);
    TEST_ASSERT_FLOAT_NEAR(0.80f, dsp->voice_params[3][0], 0.01f);
    TEST_ASSERT_FLOAT_NEAR(0.80f, dsp->perc_timbre, 0.01f);
    TEST_ASSERT_FLOAT_NEAR(0.90f, dsp->voice_params[3][1], 0.01f);
    TEST_ASSERT_FLOAT_NEAR(0.70f, dsp->voice_params[3][2], 0.01f);
    TEST_ASSERT_FLOAT_NEAR(0.30f, dsp->voice_params[3][3], 0.01f);

    /* Tap T3 toggles Saw (0.0) <-> Square (1.0) */
    TEST_ASSERT_FLOAT_NEAR(0.0f, dsp->bass_wave_blend, 0.01f);
    snap.buttons_down = SP1_BTN_BIT(SP1_BTN_TRACK_3);
    snap.buttons_pressed = SP1_BTN_BIT(SP1_BTN_TRACK_3);
    snap.buttons_released = 0U;
    sp1_ui_mapper_update(&ui, &seq, &snap);
    snap.buttons_down = 0U;
    snap.buttons_pressed = 0U;
    snap.buttons_released = SP1_BTN_BIT(SP1_BTN_TRACK_3);
    sp1_ui_mapper_update(&ui, &seq, &snap);
    TEST_ASSERT_FLOAT_NEAR(1.0f, dsp->bass_wave_blend, 0.01f);

    /* Tap T4 toggles Track 4 Mute */
    TEST_ASSERT(!sp1_seq_is_track_muted(&seq, SP1_SEQ_TRACK_BASS));
    snap.buttons_down = SP1_BTN_BIT(SP1_BTN_TRACK_4);
    snap.buttons_pressed = SP1_BTN_BIT(SP1_BTN_TRACK_4);
    snap.buttons_released = 0U;
    sp1_ui_mapper_update(&ui, &seq, &snap);
    snap.buttons_down = 0U;
    snap.buttons_pressed = 0U;
    snap.buttons_released = SP1_BTN_BIT(SP1_BTN_TRACK_4);
    sp1_ui_mapper_update(&ui, &seq, &snap);
    TEST_ASSERT(sp1_seq_is_track_muted(&seq, SP1_SEQ_TRACK_BASS));

    /* Tap FWD / RWD transposes Root +1 / -1 semitone */
    const uint8_t root0 = sp1_seq_bass_get_root(&seq);
    snap.buttons_down = SP1_BTN_BIT(SP1_BTN_FWD);
    snap.buttons_pressed = SP1_BTN_BIT(SP1_BTN_FWD);
    snap.buttons_released = 0U;
    sp1_ui_mapper_update(&ui, &seq, &snap);
    TEST_ASSERT_EQ_U32((uint32_t)(root0 + 1U), (uint32_t)sp1_seq_bass_get_root(&seq));
    snap.buttons_down = SP1_BTN_BIT(SP1_BTN_RWD);
    snap.buttons_pressed = SP1_BTN_BIT(SP1_BTN_RWD);
    snap.buttons_released = SP1_BTN_BIT(SP1_BTN_FWD);
    sp1_ui_mapper_update(&ui, &seq, &snap);
    TEST_ASSERT_EQ_U32((uint32_t)root0, (uint32_t)sp1_seq_bass_get_root(&seq));

    /* Hold T1 + F2 selects Scale; releasing T1 after fader move does NOT mutate */
    snap.buttons_down = SP1_BTN_BIT(SP1_BTN_TRACK_1);
    snap.buttons_pressed = SP1_BTN_BIT(SP1_BTN_TRACK_1);
    snap.buttons_released = SP1_BTN_BIT(SP1_BTN_RWD);
    sp1_ui_mapper_update(&ui, &seq, &snap);
    snap.buttons_pressed = 0U;
    snap.buttons_released = 0U;
    snap.fader_raw[1] = 2448U; snap.fader_norm[1] = 0.60f; /* Scale 3 (Dorian) */
    sp1_ui_mapper_update(&ui, &seq, &snap);
    TEST_ASSERT_EQ_U32((uint32_t)SP1_BASS_SCALE_DORIAN, (uint32_t)sp1_seq_bass_get_scale(&seq));

    /* Hold T2 + F3 sets Pre-Filter Overdrive */
    snap.buttons_down = SP1_BTN_BIT(SP1_BTN_TRACK_2);
    snap.buttons_pressed = SP1_BTN_BIT(SP1_BTN_TRACK_2);
    snap.buttons_released = SP1_BTN_BIT(SP1_BTN_TRACK_1);
    sp1_ui_mapper_update(&ui, &seq, &snap);
    snap.buttons_pressed = 0U;
    snap.buttons_released = 0U;
    snap.fader_raw[2] = 3672U; snap.fader_norm[2] = 0.90f;
    sp1_ui_mapper_update(&ui, &seq, &snap);
    TEST_ASSERT_FLOAT_NEAR(0.90f, dsp->bass_drive, 0.01f);
}

int main(void) {
    RUN_TEST(test_bass303_scales_and_mutate);
    RUN_TEST(test_bass303_midi_channel2_and_legato);
    RUN_TEST(test_bass303_dsp_sound_and_stability);
    RUN_TEST(test_ui_mode5_acid_controls_and_leds);
    return sp1_test_summary();
}
