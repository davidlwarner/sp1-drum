#include "core/engine_api.h"

#include <stddef.h>
#include <string.h>

#include "core/sequencer.h"
#include "core/ui_mapper.h"
#include "dsp/drum_voices.h"
#include "dsp/master_fx.h"
#include "hal/hal_audio.h"

/* Static RAM: ~808 B sequencer + ~256 B UI mapper + ~652 B synth + ~49,352 B master FX */
static sp1_sequencer_t g_sequencer;
static sp1_ui_mapper_t g_ui_mapper;
static sp1_drum_synth_t g_drum_synth;
static sp1_master_fx_t g_master_fx;
static uint8_t g_applied_kit_seq = 0U;

/* Static RAM: 4 * 96 * 4 B = 1,536 B audio callback float block buffers */
static float g_dsp_main_l[SP1_AUDIO_BLOCK_FRAMES];
static float g_dsp_main_r[SP1_AUDIO_BLOCK_FRAMES];
static float g_dsp_send_l[SP1_AUDIO_BLOCK_FRAMES];
static float g_dsp_send_r[SP1_AUDIO_BLOCK_FRAMES];

const char *sp1_engine_name(void) {
    return "takt-drum";
}

void sp1_engine_init(void) {
    sp1_seq_init(&g_sequencer);
    sp1_ui_mapper_init(&g_ui_mapper);
    sp1_drum_voices_init(&g_drum_synth);
    sp1_master_fx_init(&g_master_fx);
    g_applied_kit_seq = 0U;
}

void sp1_engine_reset_ui_latch(void) {
    g_ui_mapper.initialized = false;
}

void sp1_engine_set_power_state(float battery_0_to_1, bool is_charging, bool usb_present) {
    sp1_ui_mapper_set_power_state(&g_ui_mapper, battery_0_to_1, is_charging, usb_present);
}

void sp1_engine_poll_ui(const sp1_controls_snapshot_t *snap, uint32_t dt_ms) {
    if (snap == NULL) {
        return;
    }
    const bool was_running = sp1_seq_is_running(&g_sequencer);
    sp1_ui_mapper_update_ex(&g_ui_mapper, &g_sequencer, snap, dt_ms);
    if (was_running && !sp1_seq_is_running(&g_sequencer)) {
        sp1_drum_voices_release_bass(&g_drum_synth);
    }

    const sp1_ui_dsp_params_t *dsp = sp1_ui_mapper_get_dsp_params(&g_ui_mapper);
    if (dsp != NULL) {
        if (dsp->kit_change_seq != g_applied_kit_seq) {
            sp1_drum_voices_load_kit(&g_drum_synth, dsp->active_kit);
            g_applied_kit_seq = dsp->kit_change_seq;
        }
        for (uint8_t t = 0U; t < SP1_SEQ_NUM_TRACKS; ++t) {
            for (uint8_t p = 0U; p < SP1_UI_NUM_VOICE_PARAMS; ++p) {
                sp1_drum_voices_set_voice_param(
                    &g_drum_synth, t, p, dsp->voice_params[t][p]);
            }
            sp1_drum_voices_set_track_mix(&g_drum_synth,
                                          t,
                                          dsp->track_level[t],
                                          dsp->track_pan[t],
                                          dsp->track_delay_send[t],
                                          dsp->track_tone[t]);
        }
        sp1_drum_voices_set_bass_extra(&g_drum_synth,
                                       dsp->bass_wave_blend,
                                       dsp->bass_accent_amt,
                                       dsp->bass_drive);

        sp1_siren_config_t siren_cfg;
        memset(&siren_cfg, 0, sizeof(siren_cfg));
        siren_cfg.gate = dsp->siren_gate;
        siren_cfg.wave = dsp->siren_wave;
        siren_cfg.retrig_seq = dsp->siren_retrig_seq;
        siren_cfg.sweep_to_tune = dsp->siren_sweep_to_tune;
        siren_cfg.lfo_sync = dsp->siren_lfo_sync;
        siren_cfg.tune = dsp->siren_pitch;
        siren_cfg.lfo_rate = dsp->siren_lfo_rate;
        siren_cfg.sweep = dsp->siren_sweep;
        siren_cfg.decay_throw = dsp->siren_delay_send;
        siren_cfg.bpm_x100 = sp1_seq_get_bpm_x100(&g_sequencer);
        sp1_drum_voices_set_siren_ex(&g_drum_synth, &siren_cfg);

        sp1_master_fx_set_dj_filter(&g_master_fx, dsp->dj_filter_pos, dsp->dj_resonance_q);
        sp1_master_fx_set_stutter(&g_master_fx, (sp1_stutter_div_t)dsp->stutter_div);
        sp1_master_fx_set_bitcrusher(&g_master_fx, dsp->crush_amount);
        sp1_master_fx_set_dub_delay(
            &g_master_fx, dsp->dub_delay_wet, dsp->dub_delay_feedback);
        sp1_master_fx_set_dub_delay_time(
            &g_master_fx, dsp->dub_delay_time, dsp->dub_delay_free_dragging);
        sp1_master_fx_set_siren_throw(
            &g_master_fx, dsp->siren_gate, dsp->siren_delay_send);
    }
}

void sp1_engine_stop_transport(void) {
    sp1_seq_stop(&g_sequencer);
}

bool sp1_engine_is_running(void) {
    return sp1_seq_is_running(&g_sequencer);
}

uint8_t sp1_engine_get_master_volume(void) {
    return sp1_ui_mapper_get_master_volume(&g_ui_mapper);
}

void sp1_engine_step_fallback(uint64_t frame, uint32_t num_frames) {
    sp1_seq_trigger_event_t triggers[SP1_SEQ_MAX_BLOCK_TRIGGERS];
    const uint32_t trig_count = sp1_seq_process_block(&g_sequencer,
                                                      frame,
                                                      num_frames,
                                                      triggers,
                                                      SP1_SEQ_MAX_BLOCK_TRIGGERS);
    sp1_ui_mapper_on_triggers(&g_ui_mapper, triggers, trig_count);
}

void sp1_engine_render_block(uint64_t frame,
                             uint32_t num_frames,
                             int16_t *interleaved_stereo,
                             sp1_engine_cycle_fn_t read_cycles,
                             sp1_engine_stage_cycles_t *out_stage) {
    const uint32_t block_frames =
        (num_frames > SP1_AUDIO_BLOCK_FRAMES) ? SP1_AUDIO_BLOCK_FRAMES : num_frames;

    const uint32_t seq_t0 = (read_cycles != NULL) ? read_cycles() : 0U;
    sp1_seq_trigger_event_t triggers[SP1_SEQ_MAX_BLOCK_TRIGGERS];
    const uint32_t trig_count = sp1_seq_process_block(&g_sequencer,
                                                      frame,
                                                      block_frames,
                                                      triggers,
                                                      SP1_SEQ_MAX_BLOCK_TRIGGERS);
    sp1_ui_mapper_on_triggers(&g_ui_mapper, triggers, trig_count);
    const uint32_t cyc_seq = (read_cycles != NULL) ? (read_cycles() - seq_t0) : 0U;

    uint32_t block_flags = 0U;
    if (g_drum_synth.kick.active) { block_flags |= (1U << 0U); }
    if (g_drum_synth.snare.active) { block_flags |= (1U << 1U); }
    if (g_drum_synth.hat.active) { block_flags |= (1U << 2U); }
    if (g_drum_synth.bass.active) { block_flags |= (1U << 3U); }
    if (g_drum_synth.siren.gate || g_drum_synth.siren.active) { block_flags |= (1U << 4U); }
    for (uint32_t i = 0U; i < trig_count; ++i) {
        if (triggers[i].track < SP1_SEQ_NUM_TRACKS) {
            block_flags |= (1U << triggers[i].track);
        }
    }
    if (g_ui_mapper.dsp.stutter_div != 0U) { block_flags |= (1U << 5U); }
    if (g_ui_mapper.dsp.crush_amount > 0.01f) { block_flags |= (1U << 8U); }
    if (g_ui_mapper.dsp.dub_delay_wet > 0.01f) { block_flags |= (1U << 9U); }

    const uint32_t vox_t0 = (read_cycles != NULL) ? read_cycles() : 0U;
    sp1_drum_voices_render_block(&g_drum_synth,
                                 triggers,
                                 trig_count,
                                 g_dsp_main_l,
                                 g_dsp_main_r,
                                 g_dsp_send_l,
                                 g_dsp_send_r,
                                 block_frames);
    const uint32_t cyc_voices = (read_cycles != NULL) ? (read_cycles() - vox_t0) : 0U;

    const uint32_t fx_t0 = (read_cycles != NULL) ? read_cycles() : 0U;
    const uint32_t step_16th_frames =
        sp1_clock_get_step_frames(sp1_seq_clock_const(&g_sequencer));
    sp1_master_fx_process_block(&g_master_fx,
                                step_16th_frames,
                                g_dsp_main_l,
                                g_dsp_main_r,
                                g_dsp_send_l,
                                g_dsp_send_r,
                                interleaved_stereo,
                                block_frames);
    const uint32_t cyc_fx = (read_cycles != NULL) ? (read_cycles() - fx_t0) : 0U;

    if (out_stage != NULL) {
        out_stage->cyc_seq = cyc_seq;
        out_stage->cyc_voices = cyc_voices;
        out_stage->cyc_fx = cyc_fx;
        out_stage->block_flags = block_flags;
    }
}

void sp1_engine_render_leds(uint32_t dt_ms,
                            sp1_led_frame_t *out_frame,
                            sp1_engine_ui_snap_t *out_snap) {
    sp1_ui_mapper_set_siren_visual(
        &g_ui_mapper, sp1_drum_voices_get_siren_lfo_level(&g_drum_synth));
    if (out_frame != NULL) {
        sp1_ui_mapper_render_leds(&g_ui_mapper, &g_sequencer, dt_ms, out_frame);
    }
    if (out_snap != NULL) {
        uint8_t muted_mask = 0U;
        for (uint8_t t = 0U; t < SP1_SEQ_NUM_TRACKS; ++t) {
            if (sp1_seq_is_track_muted(&g_sequencer, t)) {
                muted_mask |= (uint8_t)(1U << t);
            }
        }
        out_snap->mode = (uint8_t)g_ui_mapper.mode;
        out_snap->seq_running = sp1_seq_is_running(&g_sequencer) ? 1U : 0U;
        out_snap->overlay_active = g_ui_mapper.siren_active ? 1U : 0U;
        out_snap->aux_state = g_ui_mapper.dsp.stutter_div;
        out_snap->muted_mask = muted_mask;
        out_snap->focused_track = g_ui_mapper.focused_track;
        out_snap->meter_style = (uint8_t)g_ui_mapper.meter_style;
        out_snap->pad = 0U;
        out_snap->volume_hud_ms = g_ui_mapper.volume_hud_ms;
        out_snap->mode_toast_ms = g_ui_mapper.mode_toast_ms;
        out_snap->battery_toast_ms = g_ui_mapper.battery_toast_ms;
        out_snap->meter_ms = g_ui_mapper.meter_ms;
    }
}
