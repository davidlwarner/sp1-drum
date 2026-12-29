#include "core/hiphop_seq.h"
#include "core/hiphop_ui_mapper.h"
#include "dsp/hiphop_fx.h"
#include "dsp/hiphop_voices.h"
#include "hal/sp1_hal.h"
#include "hal/sp1_hal_host.h"
#include "test_harness.h"

#include <math.h>
#include <string.h>

/* Verify total takt-hiphop static SRAM stays safely inside the 128 KB CI gate
 * (Zephyr + BSP + HAL uses ~62.4 KB, leaving ~65.6 KB for core + DSP + buffers). */
static void test_hiphop_static_sram_gate(void) {
    const size_t core_sram = sizeof(sp1_hh_seq_t) + sizeof(sp1_hh_ui_mapper_t);
    const size_t synth_sram = sizeof(sp1_hh_synth_t);
    const size_t fx_sram = sizeof(sp1_hh_fx_t);
    const size_t block_buf_sram = 7U * SP1_AUDIO_BLOCK_FRAMES * sizeof(float);
    const size_t total_hh_sram = core_sram + synth_sram + fx_sram + block_buf_sram;
    const size_t est_zephyr_hal_sram = 63900U; /* Measured ~62.4 KB on stem_player */
    const size_t est_total_firmware_sram = total_hh_sram + est_zephyr_hal_sram;

    printf("  [SRAM] hh_core=%zu B, hh_synth=%zu B, hh_fx=%zu B, block_bufs=%zu B => hiphop=%zu B\n",
           core_sram, synth_sram, fx_sram, block_buf_sram, total_hh_sram);
    printf("  [SRAM] estimated total takt-hiphop firmware SRAM = %zu / 131072 B (%.1f%%)\n",
           est_total_firmware_sram,
           (double)est_total_firmware_sram * 100.0 / 131072.0);

    TEST_ASSERT(core_sram <= 3072U);
    TEST_ASSERT(synth_sram <= 1024U);
    TEST_ASSERT(fx_sram <= 51200U);
    TEST_ASSERT(total_hh_sram <= 59392U);            /* <= 58 KB for all hiphop core+DSP */
    TEST_ASSERT(est_total_firmware_sram <= 131072U); /* <= 128 KB CI SRAM gate */
}

/* Stress-test worst-case simultaneous 4-voice + Root Bass + SP-303/404 FX + Brake + DJFX */
static void test_hiphop_worst_case_stress(void) {
    const sp1_hal_host_config_t cfg = { NULL, NULL, false };
    sp1_hal_host_configure(&cfg);
    TEST_ASSERT_EQ_INT(0, sp1_hal_init());

    static sp1_hh_seq_t seq;
    static sp1_hh_ui_mapper_t ui;
    static sp1_hh_synth_t synth;
    static sp1_hh_fx_t fx;

    sp1_hh_seq_init(&seq);
    sp1_hh_ui_init(&ui);
    sp1_hh_voices_init(&synth);
    sp1_hh_fx_init(&fx);

    sp1_hh_seq_load_kit(&seq, 1U); /* Dilla Donuts */
    sp1_hh_voices_load_kit(&synth, 1U);
    for (uint8_t t = 0U; t < SP1_HH_NUM_TRACKS; ++t) {
        sp1_hh_seq_set_track_density(&seq, t, 0.90f);
    }
    sp1_hh_fx_set_main_params(&fx, 0.85f, 0.25f, 0.72f, 0.75f);
    sp1_hh_fx_set_tape_params(&fx, 0.90f, 0.80f, 0.82f, 0.45f);
    sp1_hh_seq_start(&seq);

    float dry_l[SP1_AUDIO_BLOCK_FRAMES], dry_r[SP1_AUDIO_BLOCK_FRAMES];
    float send_l[SP1_AUDIO_BLOCK_FRAMES], send_r[SP1_AUDIO_BLOCK_FRAMES];
    float thr_l[SP1_AUDIO_BLOCK_FRAMES], thr_r[SP1_AUDIO_BLOCK_FRAMES];
    float duck[SP1_AUDIO_BLOCK_FRAMES];
    float out_l[SP1_AUDIO_BLOCK_FRAMES], out_r[SP1_AUDIO_BLOCK_FRAMES];
    int16_t pcm[SP1_AUDIO_BLOCK_SAMPLES];

    float peak = 0.0f;
    for (uint32_t b = 0U; b < 600U; ++b) {
        if (b == 120U) {
            sp1_hh_fx_set_live_mfx(&fx, true, false, SP1_HH_DJFX_DIV_1_16, 0.75f, false);
        } else if (b == 260U) {
            sp1_hh_fx_set_live_mfx(&fx, false, true, SP1_HH_DJFX_DIV_1_32, 0.65f, true);
        } else if (b == 380U) {
            sp1_hh_seq_set_drum_drop(&seq, true);
            sp1_hh_fx_set_live_mfx(&fx, false, false, SP1_HH_DJFX_DIV_1_16, 1.0f, true);
            sp1_hh_fx_set_main_params(&fx, 0.85f, 0.80f, 0.72f, 0.75f);
        } else if (b == 480U) {
            sp1_hh_seq_set_drum_drop(&seq, false);
            sp1_hh_fx_set_live_mfx(&fx, false, false, SP1_HH_DJFX_DIV_1_16, 1.0f, false);
        }

        sp1_seq_trigger_event_t trigs[SP1_HH_SEQ_MAX_BLOCK_TRIGGERS];
        const uint32_t n = sp1_hh_seq_process_block(&seq,
                                                    (uint64_t)b * SP1_AUDIO_BLOCK_FRAMES,
                                                    SP1_AUDIO_BLOCK_FRAMES,
                                                    trigs,
                                                    SP1_HH_SEQ_MAX_BLOCK_TRIGGERS);
        sp1_hh_ui_on_triggers(&ui, trigs, n);

        sp1_hh_voices_render_block(&synth, trigs, n,
                                   dry_l, dry_r, send_l, send_r,
                                   thr_l, thr_r, duck,
                                   SP1_AUDIO_BLOCK_FRAMES);

        sp1_hh_fx_process_block(&fx,
                                sp1_hh_seq_get_step_frames(&seq),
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
    sp1_hh_seq_stop(&seq);
    sp1_hal_shutdown();
}

int main(void) {
    RUN_TEST(test_hiphop_static_sram_gate);
    RUN_TEST(test_hiphop_worst_case_stress);
    return sp1_test_summary();
}
