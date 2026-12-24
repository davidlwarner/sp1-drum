#include "core/dub_ui_mapper.h"
#include "test_harness.h"

#include <string.h>

static void make_snap(sp1_controls_snapshot_t *snap, uint16_t f0, uint16_t f1, uint16_t f2, uint16_t f3) {
    memset(snap, 0, sizeof(*snap));
    snap->fader_raw[0] = f0;
    snap->fader_raw[1] = f1;
    snap->fader_raw[2] = f2;
    snap->fader_raw[3] = f3;
    for (uint32_t i = 0U; i < 4U; ++i) {
        snap->fader_norm[i] = (float)snap->fader_raw[i] / (float)SP1_FADER_RAW_MAX;
    }
}

static void test_fn_mode_cycling_and_poweroff(void) {
    sp1_dub_ui_mapper_t ui;
    sp1_dub_seq_t seq;
    sp1_controls_snapshot_t snap;

    sp1_dub_ui_init(&ui);
    sp1_dub_seq_init(&seq);
    make_snap(&snap, 2040U, 2040U, 2040U, 2040U);
    sp1_dub_ui_update_ex(&ui, &seq, &snap, 20U);
    TEST_ASSERT_EQ_INT(SP1_DUB_UI_MODE_DUB, sp1_dub_ui_get_mode(&ui));

    /* 5 short Fn taps (< 200 ms) cycle Modes 0 -> 1 -> 2 -> 3 -> 4 -> 0 */
    for (uint32_t m = 1U; m <= SP1_DUB_UI_MODE_COUNT; ++m) {
        snap.buttons_down = SP1_BTN_BIT(SP1_BTN_FN);
        snap.buttons_pressed = SP1_BTN_BIT(SP1_BTN_FN);
        snap.buttons_released = 0U;
        sp1_dub_ui_update_ex(&ui, &seq, &snap, 60U);

        snap.buttons_down = 0U;
        snap.buttons_pressed = 0U;
        snap.buttons_released = SP1_BTN_BIT(SP1_BTN_FN);
        sp1_dub_ui_update_ex(&ui, &seq, &snap, 20U);

        TEST_ASSERT_EQ_INT((int)(m % SP1_DUB_UI_MODE_COUNT), sp1_dub_ui_get_mode(&ui));
    }

    /* Fn hold >= 3000 ms while STOPPED requests SYSTEM_OFF */
    TEST_ASSERT(!sp1_dub_ui_poweroff_requested(&ui));
    snap.buttons_down = SP1_BTN_BIT(SP1_BTN_FN);
    snap.buttons_pressed = SP1_BTN_BIT(SP1_BTN_FN);
    snap.buttons_released = 0U;
    sp1_dub_ui_update_ex(&ui, &seq, &snap, 20U);
    snap.buttons_pressed = 0U;
    for (uint32_t i = 0U; i < 155U; ++i) {
        sp1_dub_ui_update_ex(&ui, &seq, &snap, 20U);
    }
    TEST_ASSERT(sp1_dub_ui_poweroff_requested(&ui));
}

static void test_standalone_volume_and_play(void) {
    sp1_dub_ui_mapper_t ui;
    sp1_dub_seq_t seq;
    sp1_controls_snapshot_t snap;

    sp1_dub_ui_init(&ui);
    sp1_dub_seq_init(&seq);
    make_snap(&snap, 2040U, 2040U, 2040U, 2040U);
    sp1_dub_ui_update_ex(&ui, &seq, &snap, 20U);

    TEST_ASSERT_EQ_U32(64U, sp1_dub_ui_get_master_volume(&ui));

    /* Vol+ increments by 8 */
    snap.buttons_down = SP1_BTN_BIT(SP1_BTN_VOL_UP);
    snap.buttons_pressed = SP1_BTN_BIT(SP1_BTN_VOL_UP);
    sp1_dub_ui_update_ex(&ui, &seq, &snap, 20U);
    TEST_ASSERT_EQ_U32(72U, sp1_dub_ui_get_master_volume(&ui));

    /* Vol- decrements by 8 */
    snap.buttons_down = SP1_BTN_BIT(SP1_BTN_VOL_DOWN);
    snap.buttons_pressed = SP1_BTN_BIT(SP1_BTN_VOL_DOWN);
    sp1_dub_ui_update_ex(&ui, &seq, &snap, 20U);
    TEST_ASSERT_EQ_U32(64U, sp1_dub_ui_get_master_volume(&ui));

    /* Play toggles transport start / stop */
    TEST_ASSERT(!sp1_dub_seq_is_running(&seq));
    snap.buttons_down = SP1_BTN_BIT(SP1_BTN_PLAY);
    snap.buttons_pressed = SP1_BTN_BIT(SP1_BTN_PLAY);
    sp1_dub_ui_update_ex(&ui, &seq, &snap, 20U);
    TEST_ASSERT(sp1_dub_seq_is_running(&seq));

    sp1_dub_ui_update_ex(&ui, &seq, &snap, 20U);
    TEST_ASSERT(!sp1_dub_seq_is_running(&seq));
}

static void test_anti_clobber_fader_latch(void) {
    sp1_dub_ui_mapper_t ui;
    sp1_dub_seq_t seq;
    sp1_controls_snapshot_t snap;

    sp1_dub_ui_init(&ui);
    sp1_dub_seq_init(&seq);
    make_snap(&snap, 2000U, 2000U, 2000U, 2000U);
    sp1_dub_ui_update_ex(&ui, &seq, &snap, 20U);

    const float init_fb = sp1_dub_ui_get_dsp_params(&ui)->delay_feedback;

    /* Jitter < 64 LSB must NOT engage fader */
    make_snap(&snap, 2050U, 2000U, 2000U, 2000U);
    sp1_dub_ui_update_ex(&ui, &seq, &snap, 20U);
    TEST_ASSERT_FLOAT_NEAR(init_fb, sp1_dub_ui_get_dsp_params(&ui)->delay_feedback, 1.0e-5f);

    /* Move >= 64 LSB engages fader and updates delay_feedback */
    make_snap(&snap, 3600U, 2000U, 2000U, 2000U);
    sp1_dub_ui_update_ex(&ui, &seq, &snap, 20U);
    TEST_ASSERT(sp1_dub_ui_get_dsp_params(&ui)->delay_feedback > 0.75f);
}

static void test_fn_dub_moves_overlay_while_playing(void) {
    sp1_dub_ui_mapper_t ui;
    sp1_dub_seq_t seq;
    sp1_controls_snapshot_t snap;

    sp1_dub_ui_init(&ui);
    sp1_dub_seq_init(&seq);
    sp1_dub_seq_start(&seq);
    make_snap(&snap, 2000U, 2000U, 2000U, 2000U);
    sp1_dub_ui_update_ex(&ui, &seq, &snap, 20U);

    /* Hold Fn while playing >= 200 ms activates Dub Moves overlay, NEVER poweroff */
    snap.buttons_down = SP1_BTN_BIT(SP1_BTN_FN);
    snap.buttons_pressed = SP1_BTN_BIT(SP1_BTN_FN);
    sp1_dub_ui_update_ex(&ui, &seq, &snap, 20U);
    snap.buttons_pressed = 0U;
    for (uint32_t i = 0U; i < 12U; ++i) {
        sp1_dub_ui_update_ex(&ui, &seq, &snap, 20U);
    }
    TEST_ASSERT(sp1_dub_ui_is_dub_moves_active(&ui));
    TEST_ASSERT(!sp1_dub_ui_poweroff_requested(&ui));

    /* Fn + T1: Momentary THROW */
    snap.buttons_down = SP1_BTN_BIT(SP1_BTN_FN) | SP1_BTN_BIT(SP1_BTN_TRACK_1);
    snap.buttons_pressed = SP1_BTN_BIT(SP1_BTN_TRACK_1);
    sp1_dub_ui_update_ex(&ui, &seq, &snap, 20U);
    TEST_ASSERT(sp1_dub_ui_get_dsp_params(&ui)->delay_throw);

    snap.buttons_down = SP1_BTN_BIT(SP1_BTN_FN);
    snap.buttons_pressed = 0U;
    snap.buttons_released = SP1_BTN_BIT(SP1_BTN_TRACK_1);
    sp1_dub_ui_update_ex(&ui, &seq, &snap, 20U);
    TEST_ASSERT(!sp1_dub_ui_get_dsp_params(&ui)->delay_throw);

    /* Fn + T2 tap: HOLD_LINE_A; long-press >= 400 ms: HOLD_ALL */
    snap.buttons_down = SP1_BTN_BIT(SP1_BTN_FN) | SP1_BTN_BIT(SP1_BTN_TRACK_2);
    snap.buttons_pressed = SP1_BTN_BIT(SP1_BTN_TRACK_2);
    snap.buttons_released = 0U;
    sp1_dub_ui_update_ex(&ui, &seq, &snap, 40U);
    snap.buttons_down = SP1_BTN_BIT(SP1_BTN_FN);
    snap.buttons_pressed = 0U;
    snap.buttons_released = SP1_BTN_BIT(SP1_BTN_TRACK_2);
    sp1_dub_ui_update_ex(&ui, &seq, &snap, 20U);
    TEST_ASSERT_EQ_INT(SP1_DUB_HOLD_LINE_A, sp1_dub_ui_get_dsp_params(&ui)->delay_hold_mode);

    /* Fn + T3: Toggle REVERSE */
    snap.buttons_down = SP1_BTN_BIT(SP1_BTN_FN) | SP1_BTN_BIT(SP1_BTN_TRACK_3);
    snap.buttons_pressed = SP1_BTN_BIT(SP1_BTN_TRACK_3);
    snap.buttons_released = 0U;
    sp1_dub_ui_update_ex(&ui, &seq, &snap, 20U);
    TEST_ASSERT(sp1_dub_ui_get_dsp_params(&ui)->delay_reverse);

    /* Fn + T4: PURGE */
    const uint8_t prev_purge = sp1_dub_ui_get_dsp_params(&ui)->delay_purge_seq;
    snap.buttons_down = SP1_BTN_BIT(SP1_BTN_FN) | SP1_BTN_BIT(SP1_BTN_TRACK_4);
    snap.buttons_pressed = SP1_BTN_BIT(SP1_BTN_TRACK_4);
    sp1_dub_ui_update_ex(&ui, &seq, &snap, 20U);
    TEST_ASSERT_EQ_U32((uint32_t)(prev_purge + 1U), sp1_dub_ui_get_dsp_params(&ui)->delay_purge_seq);

    /* Fn + FWD: +6% tempo bend */
    snap.buttons_down = SP1_BTN_BIT(SP1_BTN_FN) | SP1_BTN_BIT(SP1_BTN_FWD);
    snap.buttons_pressed = SP1_BTN_BIT(SP1_BTN_FWD);
    sp1_dub_ui_update_ex(&ui, &seq, &snap, 20U);
    TEST_ASSERT_EQ_INT(+1, sp1_clock_get_tempo_bend(&seq.clock));

    /* Releasing Fn exits overlay, resets tempo bend, and does NOT switch modes */
    snap.buttons_down = 0U;
    snap.buttons_pressed = 0U;
    snap.buttons_released = SP1_BTN_BIT(SP1_BTN_FN);
    sp1_dub_ui_update_ex(&ui, &seq, &snap, 20U);
    TEST_ASSERT(!sp1_dub_ui_is_dub_moves_active(&ui));
    TEST_ASSERT_EQ_INT(0, sp1_clock_get_tempo_bend(&seq.clock));
    TEST_ASSERT_EQ_INT(SP1_DUB_UI_MODE_DUB, sp1_dub_ui_get_mode(&ui));

    /* Next normal T1 tap must NOT be swallowed by stale btn_consumed_mask */
    TEST_ASSERT(!seq.tracks[0].muted);
    snap.buttons_down = SP1_BTN_BIT(SP1_BTN_TRACK_1);
    snap.buttons_pressed = SP1_BTN_BIT(SP1_BTN_TRACK_1);
    snap.buttons_released = 0U;
    sp1_dub_ui_update_ex(&ui, &seq, &snap, 20U);
    snap.buttons_down = 0U;
    snap.buttons_pressed = 0U;
    snap.buttons_released = SP1_BTN_BIT(SP1_BTN_TRACK_1);
    sp1_dub_ui_update_ex(&ui, &seq, &snap, 20U);
    TEST_ASSERT(seq.tracks[0].muted);
}

static void test_mode1_echo_energy_leds(void) {
    sp1_dub_ui_mapper_t ui;
    sp1_dub_seq_t seq;
    sp1_led_frame_t leds;

    sp1_dub_ui_init(&ui);
    sp1_dub_seq_init(&seq);

    const float energy[4] = { 0.90f, 0.50f, 0.25f, 0.0f };
    sp1_dub_ui_set_echo_energy(&ui, energy);
    sp1_dub_ui_render_leds(&ui, &seq, &leds);

    TEST_ASSERT(leds.track[0] > 210U);
    TEST_ASSERT(leds.track[1] > 110U && leds.track[1] < 145U);
    TEST_ASSERT(leds.track[2] > 50U && leds.track[2] < 80U);
    TEST_ASSERT(leds.track[3] <= 20U);
}

int main(void) {
    RUN_TEST(test_fn_mode_cycling_and_poweroff);
    RUN_TEST(test_standalone_volume_and_play);
    RUN_TEST(test_anti_clobber_fader_latch);
    RUN_TEST(test_fn_dub_moves_overlay_while_playing);
    RUN_TEST(test_mode1_echo_energy_leds);
    return sp1_test_summary();
}
