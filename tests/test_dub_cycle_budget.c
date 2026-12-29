#include "core/dub_seq.h"
#include "core/dub_ui_mapper.h"
#include "dsp/dub_delay.h"
#include "dsp/dub_voices.h"
#include "hal/sp1_hal.h"
#include "hal/sp1_hal_host.h"
#include "test_harness.h"

#include <math.h>
#include <string.h>

/* Verify total takt-dub static SRAM stays well inside the 128 KB CI gate
 * (Zephyr + BSP + HAL uses ~62.4 KB, leaving ~65.6 KB for core + DSP + buffers). */
static void test_dub_static_sram_gate(void) {
    const size_t core_sram = sizeof(sp1_dub_seq_t) + sizeof(sp1_dub_ui_mapper_t);
    const size_t synth_sram = sizeof(sp1_dub_synth_t);
    const size_t delay_sram = sizeof(sp1_dub_delay_t);
    const size_t block_buf_sram = 7U * SP1_AUDIO_BLOCK_FRAMES * sizeof(float);
    const size_t total_dub_sram = core_sram + synth_sram + delay_sram + block_buf_sram;
    const size_t est_zephyr_hal_sram = 63900U; /* Measured ~62.4 KB on stem_player */
    const size_t est_total_firmware_sram = total_dub_sram + est_zephyr_hal_sram;

    printf("  [SRAM] dub_core=%zu B, dub_synth=%zu B, dub_delay=%zu B, block_bufs=%zu B => dub=%zu B\n",
           core_sram, synth_sram, delay_sram, block_buf_sram, total_dub_sram);
    printf("  [SRAM] estimated total takt-dub firmware SRAM = %zu / 131072 B (%.1f%%)\n",
           est_total_firmware_sram,
           (double)est_total_firmware_sram * 100.0 / 131072.0);

    TEST_ASSERT(core_sram <= 2048U);
    TEST_ASSERT(synth_sram <= 1024U);
    TEST_ASSERT(delay_sram <= 51200U);
    TEST_ASSERT(total_dub_sram <= 57344U);           /* <= 56 KB for all dub core+DSP */
    TEST_ASSERT(est_total_firmware_sram <= 131072U); /* <= 128 KB CI SRAM gate */
}

/* Stress-test worst-case simultaneous 4-voice + Surface + 4-line delay + Dub Moves */
static void test_dub_worst_case_stress(void) {
    const sp1_hal_host_config_t cfg = { NULL, NULL, false };
    sp1_hal_host_configure(&cfg);
    TEST_ASSERT_EQ_INT(0, sp1_hal_init());

    static sp1_dub_seq_t seq;
    static sp1_dub_ui_mapper_t ui;
    static sp1_dub_synth_t synth;
    static sp1_dub_delay_t delay;

    sp1_dub_seq_init(&seq);
    sp1_dub_ui_init(&ui);
    sp1_dub_voices_init(&synth);
    sp1_dub_delay_init(&delay);

    sp1_dub_seq_load_kit(&seq, 3U); /* Industrial: dense Euclidean chord + driven kick/sub/hat */
    sp1_dub_voices_load_kit(&synth, 3U);
    sp1_dub_voices_set_surface(&synth, 0.85f);
    sp1_dub_delay_set_route(&delay, SP1_DUB_ROUTE_MATRIX);
    sp1_dub_delay_set_params(&delay, 0.88f, 0.72f, 0.90f, 0.85f);
    sp1_dub_delay_set_wow(&delay, 1.0f);
    sp1_dub_seq_start(&seq);

    float dry_l[SP1_AUDIO_BLOCK_FRAMES], dry_r[SP1_AUDIO_BLOCK_FRAMES];
    float send_l[SP1_AUDIO_BLOCK_FRAMES], send_r[SP1_AUDIO_BLOCK_FRAMES];
    float thr_l[SP1_AUDIO_BLOCK_FRAMES], thr_r[SP1_AUDIO_BLOCK_FRAMES];
    float duck[SP1_AUDIO_BLOCK_FRAMES];
    float out_l[SP1_AUDIO_BLOCK_FRAMES], out_r[SP1_AUDIO_BLOCK_FRAMES];
    int16_t pcm[SP1_AUDIO_BLOCK_SAMPLES];

    float peak = 0.0f;
    for (uint32_t b = 0U; b < 500U; ++b) {
        if (b == 120U) { sp1_dub_delay_set_throw(&delay, true); }
        if (b == 200U) { sp1_dub_delay_set_throw(&delay, false); sp1_dub_delay_set_hold(&delay, SP1_DUB_HOLD_ALL); }
        if (b == 260U) { sp1_dub_delay_set_hold_speed(&delay, SP1_DUB_SPEED_2X); sp1_dub_delay_set_reverse(&delay, true); }
        if (b == 340U) { sp1_dub_delay_set_hold(&delay, SP1_DUB_HOLD_OFF); sp1_dub_delay_set_reverse(&delay, false); }
        if (b == 420U) { sp1_dub_delay_trigger_purge(&delay); }

        sp1_seq_trigger_event_t trigs[SP1_DUB_SEQ_MAX_BLOCK_TRIGGERS];
        const uint32_t n = sp1_dub_seq_process_block(
            &seq, (uint64_t)b * SP1_AUDIO_BLOCK_FRAMES, SP1_AUDIO_BLOCK_FRAMES,
            trigs, SP1_DUB_SEQ_MAX_BLOCK_TRIGGERS);
        sp1_dub_ui_on_triggers(&ui, trigs, n);

        sp1_dub_voices_render_block(&synth, trigs, n,
                                    dry_l, dry_r, send_l, send_r,
                                    thr_l, thr_r, duck,
                                    SP1_AUDIO_BLOCK_FRAMES);

        sp1_dub_delay_process_block(&delay,
                                    sp1_dub_seq_get_step_frames(&seq),
                                    dry_l, dry_r, send_l, send_r,
                                    thr_l, thr_r, duck,
                                    out_l, out_r, pcm,
                                    SP1_AUDIO_BLOCK_FRAMES);

        for (uint32_t i = 0U; i < SP1_AUDIO_BLOCK_FRAMES; ++i) {
            TEST_ASSERT(isfinite(out_l[i]) && isfinite(out_r[i]));
            TEST_ASSERT(fabsf(out_l[i]) <= 1.0001f);
            TEST_ASSERT(fabsf(out_r[i]) <= 1.0001f);
            if (fabsf(out_l[i]) > peak) { peak = fabsf(out_l[i]); }
        }
    }

    TEST_ASSERT(peak > 0.15f);
    sp1_dub_seq_stop(&seq);
    sp1_hal_shutdown();
}

int main(void) {
    RUN_TEST(test_dub_static_sram_gate);
    RUN_TEST(test_dub_worst_case_stress);
    return sp1_test_summary();
}
