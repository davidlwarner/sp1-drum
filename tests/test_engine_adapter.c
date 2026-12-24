#include "core/engine_api.h"
#include "hal/sp1_hal.h"
#include "hal/sp1_hal_host.h"
#include "test_harness.h"

#include <string.h>

static void test_engine_adapter_lifecycle(void) {
    const sp1_hal_host_config_t cfg = { NULL, NULL, false };
    sp1_hal_host_configure(&cfg);
    TEST_ASSERT_EQ_INT(0, sp1_hal_init());

    sp1_engine_init();
    TEST_ASSERT(sp1_engine_name() != NULL);
    TEST_ASSERT(!sp1_engine_is_running());
    TEST_ASSERT_EQ_U32(SP1_ENGINE_VOLUME_DEFAULT, sp1_engine_get_master_volume());

    /* Press Play via control snapshot -> engine starts running */
    sp1_controls_snapshot_t snap;
    memset(&snap, 0, sizeof(snap));
    snap.buttons_down = SP1_BTN_BIT(SP1_BTN_PLAY);
    snap.buttons_pressed = SP1_BTN_BIT(SP1_BTN_PLAY);
    sp1_engine_set_power_state(0.80f, false, true);
    sp1_engine_poll_ui(&snap, 20U);
    TEST_ASSERT(sp1_engine_is_running());

    int16_t pcm[SP1_AUDIO_BLOCK_SAMPLES];
    sp1_engine_stage_cycles_t stage;
    bool non_zero = false;
    for (uint32_t b = 0U; b < 20U; ++b) {
        sp1_engine_render_block((uint64_t)b * SP1_AUDIO_BLOCK_FRAMES,
                                SP1_AUDIO_BLOCK_FRAMES,
                                pcm, NULL, &stage);
        for (uint32_t i = 0U; i < SP1_AUDIO_BLOCK_SAMPLES; ++i) {
            if (pcm[i] != 0) {
                non_zero = true;
            }
        }
    }
    TEST_ASSERT(non_zero);

    sp1_led_frame_t leds;
    sp1_engine_ui_snap_t ui_snap;
    sp1_engine_render_leds(20U, &leds, &ui_snap);
    TEST_ASSERT_EQ_INT(1, ui_snap.seq_running);

    sp1_engine_stop_transport();
    TEST_ASSERT(!sp1_engine_is_running());
    sp1_engine_reset_ui_latch();
    sp1_hal_shutdown();
}

int main(void) {
    RUN_TEST(test_engine_adapter_lifecycle);
    return sp1_test_summary();
}
