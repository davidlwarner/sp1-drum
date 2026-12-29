#include "core/hiphop_ui_mapper.h"
#include "hal/sp1_hal.h"
#include "hal/sp1_hal_host.h"
#include "test_harness.h"

#include <math.h>
#include <string.h>

static sp1_controls_snapshot_t make_snap(uint16_t raw0, uint16_t raw1, uint16_t raw2, uint16_t raw3,
                                         uint16_t down, uint16_t pressed, uint16_t released) {
    sp1_controls_snapshot_t s;
    memset(&s, 0, sizeof(s));
    s.fader_raw[0] = raw0; s.fader_norm[0] = (float)raw0 / (float)SP1_FADER_RAW_MAX;
    s.fader_raw[1] = raw1; s.fader_norm[1] = (float)raw1 / (float)SP1_FADER_RAW_MAX;
    s.fader_raw[2] = raw2; s.fader_norm[2] = (float)raw2 / (float)SP1_FADER_RAW_MAX;
    s.fader_raw[3] = raw3; s.fader_norm[3] = (float)raw3 / (float)SP1_FADER_RAW_MAX;
    s.buttons_down = down;
    s.buttons_pressed = pressed;
    s.buttons_released = released;
    return s;
}

static void test_hiphop_ui_mode_cycle_and_anti_clobber(void) {
    const sp1_hal_host_config_t cfg = { NULL, NULL, false };
    sp1_hal_host_configure(&cfg);
    TEST_ASSERT_EQ_INT(0, sp1_hal_init());

    static sp1_hh_seq_t seq;
    static sp1_hh_ui_mapper_t ui;
    sp1_hh_seq_init(&seq);
    sp1_hh_ui_init(&ui);

    /* Initial latch at fader_raw = 2040 */
    sp1_controls_snapshot_t s = make_snap(2040U, 2040U, 2040U, 2040U, 0U, 0U, 0U);
    sp1_hh_ui_update_ex(&ui, &seq, &s, 20U);
    const float orig_comp = ui.dsp.vinyl_comp;

    /* Small jitter (< 64) must NOT clobber vinyl_comp */
    s = make_snap(2080U, 2040U, 2040U, 2040U, 0U, 0U, 0U);
    sp1_hh_ui_update_ex(&ui, &seq, &s, 20U);
    TEST_ASSERT(fabsf(ui.dsp.vinyl_comp - orig_comp) < 0.001f);

    /* Deliberate move (>= 64) engages F1 */
    s = make_snap(3600U, 2040U, 2040U, 2040U, 0U, 0U, 0U);
    sp1_hh_ui_update_ex(&ui, &seq, &s, 20U);
    TEST_ASSERT(ui.dsp.vinyl_comp > 0.80f);

    /* Short-press Fn cycles through all 5 modes back to VINYL */
    for (uint32_t m = 1U; m <= SP1_HH_UI_MODE_COUNT; ++m) {
        s = make_snap(3600U, 2040U, 2040U, 2040U,
                      SP1_BTN_BIT(SP1_BTN_FN), SP1_BTN_BIT(SP1_BTN_FN), 0U);
        sp1_hh_ui_update_ex(&ui, &seq, &s, 40U);
        s = make_snap(3600U, 2040U, 2040U, 2040U,
                      0U, 0U, SP1_BTN_BIT(SP1_BTN_FN));
        sp1_hh_ui_update_ex(&ui, &seq, &s, 20U);
        TEST_ASSERT_EQ_U32(m % SP1_HH_UI_MODE_COUNT, (uint32_t)sp1_hh_ui_get_mode(&ui));
    }

    sp1_hal_shutdown();
}

static void test_hiphop_ui_sp404_live_mfx_overlay(void) {
    const sp1_hal_host_config_t cfg = { NULL, NULL, false };
    sp1_hal_host_configure(&cfg);
    TEST_ASSERT_EQ_INT(0, sp1_hal_init());

    static sp1_hh_seq_t seq;
    static sp1_hh_ui_mapper_t ui;
    sp1_hh_seq_init(&seq);
    sp1_hh_ui_init(&ui);

    /* Start playback via standalone Play */
    sp1_controls_snapshot_t s = make_snap(2040U, 2040U, 2040U, 2040U,
                                          SP1_BTN_BIT(SP1_BTN_PLAY), SP1_BTN_BIT(SP1_BTN_PLAY), 0U);
    sp1_hh_ui_update_ex(&ui, &seq, &s, 20U);
    TEST_ASSERT(sp1_hh_seq_is_running(&seq));

    /* Hold Fn + T1 -> Vinyl Brake engages without changing mode */
    s = make_snap(2040U, 2040U, 2040U, 2040U,
                  SP1_BTN_BIT(SP1_BTN_FN) | SP1_BTN_BIT(SP1_BTN_TRACK_1),
                  SP1_BTN_BIT(SP1_BTN_FN) | SP1_BTN_BIT(SP1_BTN_TRACK_1), 0U);
    sp1_hh_ui_update_ex(&ui, &seq, &s, 20U);
    TEST_ASSERT(ui.fn_mfx_active);
    TEST_ASSERT(ui.dsp.brake_active);
    TEST_ASSERT(!ui.dsp.djfx_active);

    /* Switch to Fn + T2 -> DJFX Looper, Fn + T3 -> Drum Drop, Fn + T4 -> Echo Throw */
    s = make_snap(2040U, 2040U, 2040U, 2040U,
                  SP1_BTN_BIT(SP1_BTN_FN) | SP1_BTN_BIT(SP1_BTN_TRACK_2) |
                  SP1_BTN_BIT(SP1_BTN_TRACK_3) | SP1_BTN_BIT(SP1_BTN_TRACK_4),
                  SP1_BTN_BIT(SP1_BTN_TRACK_2), SP1_BTN_BIT(SP1_BTN_TRACK_1));
    sp1_hh_ui_update_ex(&ui, &seq, &s, 20U);
    TEST_ASSERT(!ui.dsp.brake_active);
    TEST_ASSERT(ui.dsp.djfx_active);
    TEST_ASSERT(ui.dsp.drum_drop_active);
    TEST_ASSERT(ui.dsp.echo_throw_active);
    TEST_ASSERT(seq.drum_drop_active);

    /* Release Fn -> all momentary MFX clear cleanly and mode remains VINYL */
    s = make_snap(2040U, 2040U, 2040U, 2040U, 0U, 0U, SP1_BTN_BIT(SP1_BTN_FN));
    sp1_hh_ui_update_ex(&ui, &seq, &s, 20U);
    TEST_ASSERT(!ui.fn_mfx_active);
    TEST_ASSERT(!ui.dsp.brake_active);
    TEST_ASSERT(!ui.dsp.djfx_active);
    TEST_ASSERT(!ui.dsp.drum_drop_active);
    TEST_ASSERT(!ui.dsp.echo_throw_active);
    TEST_ASSERT(!seq.drum_drop_active);
    TEST_ASSERT_EQ_U32(SP1_HH_UI_MODE_VINYL, (uint32_t)sp1_hh_ui_get_mode(&ui));

    sp1_hh_seq_stop(&seq);
    sp1_hal_shutdown();
}

static void test_hiphop_ui_mode2_chop_pads_and_leds(void) {
    const sp1_hal_host_config_t cfg = { NULL, NULL, false };
    sp1_hal_host_configure(&cfg);
    TEST_ASSERT_EQ_INT(0, sp1_hal_init());

    static sp1_hh_seq_t seq;
    static sp1_hh_ui_mapper_t ui;
    sp1_hh_seq_init(&seq);
    sp1_hh_ui_init(&ui);

    sp1_controls_snapshot_t s = make_snap(2040U, 2040U, 2040U, 2040U, 0U, 0U, 0U);
    sp1_hh_ui_set_mode(&ui, &s, SP1_HH_UI_MODE_CHORD);

    /* Tap T3 in Mode 2 -> triggers Chord Slot 2 (bar 3 of progression) */
    s = make_snap(2040U, 2040U, 2040U, 2040U,
                  SP1_BTN_BIT(SP1_BTN_TRACK_3), SP1_BTN_BIT(SP1_BTN_TRACK_3), 0U);
    sp1_hh_ui_update_ex(&ui, &seq, &s, 20U);
    TEST_ASSERT_EQ_U32(2U, seq.active_chord_bar);
    TEST_ASSERT_EQ_U32(1U, seq.manual_count);

    /* Render LEDs and verify Mode 2 Side LED 2 toast & Track LED 3 highlight */
    sp1_led_frame_t leds;
    sp1_hh_ui_render_leds(&ui, &seq, 20U, &leds);
    TEST_ASSERT(leds.play[1] == 255U);
    TEST_ASSERT(leds.track[2] >= 140U);

    /* Vol+ overrides Side LEDs with Volume HUD */
    s = make_snap(2040U, 2040U, 2040U, 2040U,
                  SP1_BTN_BIT(SP1_BTN_VOL_UP), SP1_BTN_BIT(SP1_BTN_VOL_UP), 0U);
    sp1_hh_ui_update_ex(&ui, &seq, &s, 20U);
    TEST_ASSERT_EQ_U32(SP1_HH_UI_VOLUME_DEFAULT + SP1_HH_UI_VOLUME_STEP,
                       sp1_hh_ui_get_master_volume(&ui));

    sp1_hal_shutdown();
}

static void test_hiphop_ui_fn_release_before_track_no_mute(void) {
    const sp1_hal_host_config_t cfg = { NULL, NULL, false };
    sp1_hal_host_configure(&cfg);
    TEST_ASSERT_EQ_INT(0, sp1_hal_init());

    static sp1_hh_seq_t seq;
    static sp1_hh_ui_mapper_t ui;
    sp1_hh_seq_init(&seq);
    sp1_hh_ui_init(&ui);

    /* Start playback in Mode 1 (VINYL FX) */
    sp1_controls_snapshot_t s = make_snap(2040U, 2040U, 2040U, 2040U,
                                          SP1_BTN_BIT(SP1_BTN_PLAY), SP1_BTN_BIT(SP1_BTN_PLAY), 0U);
    sp1_hh_ui_update_ex(&ui, &seq, &s, 20U);

    /* Hold Fn + T1 (Vinyl Brake) */
    s = make_snap(2040U, 2040U, 2040U, 2040U,
                  SP1_BTN_BIT(SP1_BTN_FN) | SP1_BTN_BIT(SP1_BTN_TRACK_1),
                  SP1_BTN_BIT(SP1_BTN_FN) | SP1_BTN_BIT(SP1_BTN_TRACK_1), 0U);
    sp1_hh_ui_update_ex(&ui, &seq, &s, 20U);
    TEST_ASSERT(ui.dsp.brake_active);

    /* Release Fn FIRST while T1 is still down */
    s = make_snap(2040U, 2040U, 2040U, 2040U,
                  SP1_BTN_BIT(SP1_BTN_TRACK_1), 0U, SP1_BTN_BIT(SP1_BTN_FN));
    sp1_hh_ui_update_ex(&ui, &seq, &s, 20U);
    TEST_ASSERT(!ui.fn_mfx_active);
    TEST_ASSERT(!ui.dsp.brake_active);

    /* Then release T1 -> Track 1 MUST remain unmuted! */
    s = make_snap(2040U, 2040U, 2040U, 2040U, 0U, 0U, SP1_BTN_BIT(SP1_BTN_TRACK_1));
    sp1_hh_ui_update_ex(&ui, &seq, &s, 20U);
    TEST_ASSERT(!seq.tracks[SP1_HH_TRACK_KICK].muted);

    sp1_hh_seq_stop(&seq);
    sp1_hal_shutdown();
}

static void test_hiphop_ui_stop_while_fn_held_clears_mfx(void) {
    const sp1_hal_host_config_t cfg = { NULL, NULL, false };
    sp1_hal_host_configure(&cfg);
    TEST_ASSERT_EQ_INT(0, sp1_hal_init());

    static sp1_hh_seq_t seq;
    static sp1_hh_ui_mapper_t ui;
    sp1_hh_seq_init(&seq);
    sp1_hh_ui_init(&ui);

    /* Start playback */
    sp1_controls_snapshot_t s = make_snap(2040U, 2040U, 2040U, 2040U,
                                          SP1_BTN_BIT(SP1_BTN_PLAY), SP1_BTN_BIT(SP1_BTN_PLAY), 0U);
    sp1_hh_ui_update_ex(&ui, &seq, &s, 20U);

    /* Hold Fn + T1 + T3 + FWD -> MFX overlay, brake, drum drop, and tempo bend active */
    s = make_snap(2040U, 2040U, 2040U, 2040U,
                  SP1_BTN_BIT(SP1_BTN_FN) | SP1_BTN_BIT(SP1_BTN_TRACK_1) |
                  SP1_BTN_BIT(SP1_BTN_TRACK_3) | SP1_BTN_BIT(SP1_BTN_FWD),
                  SP1_BTN_BIT(SP1_BTN_FN) | SP1_BTN_BIT(SP1_BTN_TRACK_1), 0U);
    sp1_hh_ui_update_ex(&ui, &seq, &s, 20U);
    TEST_ASSERT(ui.fn_mfx_active);
    TEST_ASSERT(ui.dsp.brake_active);
    TEST_ASSERT(ui.dsp.drum_drop_active);
    TEST_ASSERT_EQ_INT(1, sp1_clock_get_tempo_bend(&seq.clock));

    /* Press Play to stop while Fn + T1 + T3 + FWD are still held */
    s = make_snap(2040U, 2040U, 2040U, 2040U,
                  SP1_BTN_BIT(SP1_BTN_FN) | SP1_BTN_BIT(SP1_BTN_PLAY) |
                  SP1_BTN_BIT(SP1_BTN_TRACK_1) | SP1_BTN_BIT(SP1_BTN_TRACK_3) |
                  SP1_BTN_BIT(SP1_BTN_FWD),
                  SP1_BTN_BIT(SP1_BTN_PLAY), 0U);
    sp1_hh_ui_update_ex(&ui, &seq, &s, 20U);
    TEST_ASSERT(!sp1_hh_seq_is_running(&seq));
    TEST_ASSERT(!ui.fn_mfx_active);
    TEST_ASSERT(!ui.dsp.brake_active);
    TEST_ASSERT(!ui.dsp.drum_drop_active);
    TEST_ASSERT(!seq.drum_drop_active);
    TEST_ASSERT_EQ_INT(0, sp1_clock_get_tempo_bend(&seq.clock));

    /* Releasing Fn + pads afterward must not mute Track 1 */
    s = make_snap(2040U, 2040U, 2040U, 2040U, 0U, 0U,
                  SP1_BTN_BIT(SP1_BTN_FN) | SP1_BTN_BIT(SP1_BTN_TRACK_1) | SP1_BTN_BIT(SP1_BTN_TRACK_3));
    sp1_hh_ui_update_ex(&ui, &seq, &s, 20U);
    TEST_ASSERT(!seq.tracks[SP1_HH_TRACK_KICK].muted);

    sp1_hal_shutdown();
}

int main(void) {
    RUN_TEST(test_hiphop_ui_mode_cycle_and_anti_clobber);
    RUN_TEST(test_hiphop_ui_sp404_live_mfx_overlay);
    RUN_TEST(test_hiphop_ui_mode2_chop_pads_and_leds);
    RUN_TEST(test_hiphop_ui_fn_release_before_track_no_mute);
    RUN_TEST(test_hiphop_ui_stop_while_fn_held_clears_mfx);
    return sp1_test_summary();
}
