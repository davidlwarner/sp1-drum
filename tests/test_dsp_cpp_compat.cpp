#include "dsp/drum_voices.h"
#include "dsp/dub_delay.h"
#include "dsp/dub_voices.h"
#include "dsp/hiphop_fx.h"
#include "dsp/hiphop_voices.h"
#include "dsp/master_fx.h"
#include "hal/sp1_hal.h"

#include <cstdio>

int main() {
    static sp1_drum_synth_t synth{};
    static sp1_master_fx_t fx{};
    static sp1_dub_synth_t dub_synth{};
    static sp1_dub_delay_t dub_dly{};
    static sp1_hh_synth_t hh_synth{};
    static sp1_hh_fx_t hh_fx{};

    sp1_drum_voices_init(&synth);
    sp1_master_fx_init(&fx);
    sp1_dub_voices_init(&dub_synth);
    sp1_dub_delay_init(&dub_dly);
    sp1_hh_voices_init(&hh_synth);
    sp1_hh_fx_init(&hh_fx);

    sp1_drum_voices_set_snare_morph(&synth, 0.25f);
    sp1_drum_voices_set_hat_decay(&synth, 0.50f);
    sp1_drum_voices_set_perc_timbre(&synth, 0.75f);

    sp1_siren_config_t siren_cfg{};
    siren_cfg.gate = true;
    siren_cfg.wave = SP1_SIREN_WAVE_SAW_DOWN;
    siren_cfg.retrig_seq = 1U;
    siren_cfg.sweep_to_tune = true;
    siren_cfg.lfo_sync = true;
    siren_cfg.tune = 0.50f;
    siren_cfg.lfo_rate = 0.45f;
    siren_cfg.sweep = 0.30f;
    siren_cfg.decay_throw = 0.60f;
    siren_cfg.bpm_x100 = 12000U;
    sp1_drum_voices_set_siren_ex(&synth, &siren_cfg);

    sp1_master_fx_set_dj_filter(&fx, 0.50f, 1.85f);
    sp1_master_fx_set_stutter(&fx, SP1_STUTTER_OFF);
    sp1_master_fx_set_bitcrusher(&fx, 0.0f);
    sp1_master_fx_set_dub_delay(&fx, 0.25f, 0.45f);

    sp1_seq_trigger_event_t trig{};
    trig.sample_frame = 0ULL;
    trig.block_offset = 0U;
    trig.gate_frames = 2400U;
    trig.track = 0U;
    trig.step_index = 0U;
    trig.velocity = 120U;
    trig.midi_note = 36U;
    trig.accent = true;
    trig.slide = false;

    float main_l[SP1_AUDIO_BLOCK_FRAMES]{};
    float main_r[SP1_AUDIO_BLOCK_FRAMES]{};
    float send_l[SP1_AUDIO_BLOCK_FRAMES]{};
    float send_r[SP1_AUDIO_BLOCK_FRAMES]{};
    int16_t pcm[SP1_AUDIO_BLOCK_SAMPLES]{};

    sp1_drum_voices_render_block(
        &synth, &trig, 1U, main_l, main_r, send_l, send_r, SP1_AUDIO_BLOCK_FRAMES);
    sp1_master_fx_process_block(
        &fx, 6000U, main_l, main_r, send_l, send_r, pcm, SP1_AUDIO_BLOCK_FRAMES);
    sp1_dub_voices_render_block(
        &dub_synth, &trig, 1U, main_l, main_r, send_l, send_r,
        nullptr, nullptr, nullptr, SP1_AUDIO_BLOCK_FRAMES);
    sp1_dub_delay_process_block(
        &dub_dly, 6000U, main_l, main_r, send_l, send_r,
        nullptr, nullptr, nullptr, nullptr, nullptr, pcm, SP1_AUDIO_BLOCK_FRAMES);
    sp1_hh_voices_render_block(
        &hh_synth, &trig, 1U, main_l, main_r, send_l, send_r,
        nullptr, nullptr, nullptr, SP1_AUDIO_BLOCK_FRAMES);
    sp1_hh_fx_process_block(
        &hh_fx, 8000U, main_l, main_r, send_l, send_r,
        nullptr, nullptr, nullptr, nullptr, nullptr, pcm, SP1_AUDIO_BLOCK_FRAMES);

    bool non_zero = false;
    for (uint32_t i = 0U; i < SP1_AUDIO_BLOCK_SAMPLES; ++i) {
        if (pcm[i] != 0) {
            non_zero = true;
            break;
        }
    }

    if (!non_zero) {
        std::fprintf(stderr, "FAIL: expected non-zero DSP render output from C++17\n");
        return 1;
    }

    std::printf("[PASS] test_dsp_cpp_compat\n");
    return 0;
}
