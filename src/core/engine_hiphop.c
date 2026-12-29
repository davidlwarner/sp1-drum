#include "core/engine_api.h"

#include <stddef.h>

#include "core/hiphop_seq.h"
#include "core/hiphop_ui_mapper.h"
#include "dsp/hiphop_fx.h"
#include "dsp/hiphop_voices.h"
#include "hal/hal_audio.h"

/* Static RAM: ~1.2 KB hiphop_seq + ~340 B hiphop_ui + ~800 B hiphop_synth + ~49.6 KB hiphop_fx = ~52.0 KB */
static sp1_hh_seq_t g_hh_seq;
static sp1_hh_ui_mapper_t g_hh_ui;
static sp1_hh_synth_t g_hh_synth;
static sp1_hh_fx_t g_hh_fx;
static uint8_t g_applied_kit_seq = 0U;
static sp1_hh_ui_dsp_params_t g_last_dsp;
static uint32_t g_last_bpm_x100 = 0U;
static bool g_dsp_synced = false;

/* Static RAM: 7 * 96 * 4 B = 2,688 B audio callback float block buffers */
static float g_hh_dry_l[SP1_AUDIO_BLOCK_FRAMES];
static float g_hh_dry_r[SP1_AUDIO_BLOCK_FRAMES];
static float g_hh_send_l[SP1_AUDIO_BLOCK_FRAMES];
static float g_hh_send_r[SP1_AUDIO_BLOCK_FRAMES];
static float g_hh_throw_l[SP1_AUDIO_BLOCK_FRAMES];
static float g_hh_throw_r[SP1_AUDIO_BLOCK_FRAMES];
static float g_hh_duck_env[SP1_AUDIO_BLOCK_FRAMES];

const char *sp1_engine_name(void) {
    return "takt-hiphop";
}

void sp1_engine_init(void) {
    sp1_hh_seq_init(&g_hh_seq);
    sp1_hh_ui_init(&g_hh_ui);
    sp1_hh_voices_init(&g_hh_synth);
    sp1_hh_fx_init(&g_hh_fx);
    g_applied_kit_seq = 0U;
    g_last_bpm_x100 = 0U;
    g_dsp_synced = false;
}

void sp1_engine_reset_ui_latch(void) {
    g_hh_ui.initialized = false;
}

void sp1_engine_set_power_state(float battery_0_to_1, bool is_charging, bool usb_present) {
    sp1_hh_ui_set_power_state(&g_hh_ui, battery_0_to_1, is_charging, usb_present);
}

void sp1_engine_poll_ui(const sp1_controls_snapshot_t *snap, uint32_t dt_ms) {
    if (snap == NULL) {
        return;
    }
    sp1_hh_ui_update_ex(&g_hh_ui, &g_hh_seq, snap, dt_ms);

    const sp1_hh_ui_dsp_params_t *dsp = sp1_hh_ui_get_dsp_params(&g_hh_ui);
    if (dsp != NULL) {
        bool force = !g_dsp_synced;
        if (dsp->kit_change_seq != g_applied_kit_seq) {
            sp1_hh_voices_load_kit(&g_hh_synth, dsp->active_kit);
            g_applied_kit_seq = dsp->kit_change_seq;
            /* Mirror the kit values already applied by sp1_hh_voices_load_kit() into g_last_dsp
             * so we avoid 16x redundant sp1_hh_voices_set_voice_param() libm spikes in this 2 ms block. */
            for (uint8_t t = 0U; t < SP1_HH_NUM_TRACKS; ++t) {
                for (uint8_t p = 0U; p < SP1_HH_NUM_VOICE_PARAMS; ++p) {
                    g_last_dsp.voice_params[t][p] = g_hh_synth.voice_params[t][p];
                }
            }
            g_last_dsp.chord_engine = (uint8_t)g_hh_synth.chord.engine;
            g_last_dsp.root_bass_level = g_hh_synth.voice_params[SP1_HH_TRACK_CHORD][2];
        }

        const uint32_t bpm_x100 = sp1_hh_seq_get_bpm_x100(&g_hh_seq);
        if (force || bpm_x100 != g_last_bpm_x100) {
            sp1_hh_voices_set_bpm(&g_hh_synth, (float)bpm_x100 * 0.01f);
            g_last_bpm_x100 = bpm_x100;
        }

        if (force ||
            dsp->chord_engine != g_last_dsp.chord_engine ||
            dsp->root_bass_level != g_last_dsp.root_bass_level ||
            dsp->stereo_spread != g_last_dsp.stereo_spread) {
            sp1_hh_voices_set_chord_config(&g_hh_synth,
                                           (sp1_hh_chord_engine_t)dsp->chord_engine,
                                           dsp->root_bass_level,
                                           dsp->stereo_spread);
        }

        for (uint8_t t = 0U; t < SP1_HH_NUM_TRACKS; ++t) {
            for (uint8_t p = 0U; p < SP1_HH_NUM_VOICE_PARAMS; ++p) {
                if (force || dsp->voice_params[t][p] != g_last_dsp.voice_params[t][p]) {
                    sp1_hh_voices_set_voice_param(&g_hh_synth, t, p, dsp->voice_params[t][p]);
                }
            }
            if (force ||
                dsp->track_level[t] != g_last_dsp.track_level[t] ||
                dsp->track_pan[t] != g_last_dsp.track_pan[t] ||
                dsp->track_echo_send[t] != g_last_dsp.track_echo_send[t] ||
                dsp->track_tone[t] != g_last_dsp.track_tone[t] ||
                dsp->track_duck[t] != g_last_dsp.track_duck[t]) {
                sp1_hh_voices_set_track_mix(&g_hh_synth,
                                            t,
                                            dsp->track_level[t],
                                            dsp->track_pan[t],
                                            dsp->track_echo_send[t],
                                            dsp->track_tone[t],
                                            dsp->track_duck[t]);
            }
        }

        if (force ||
            dsp->vinyl_comp != g_last_dsp.vinyl_comp ||
            dsp->isolator != g_last_dsp.isolator ||
            dsp->grit != g_last_dsp.grit ||
            dsp->echo_wet != g_last_dsp.echo_wet) {
            sp1_hh_fx_set_main_params(&g_hh_fx,
                                      dsp->vinyl_comp,
                                      dsp->isolator,
                                      dsp->grit,
                                      dsp->echo_wet);
        }

        if (force ||
            dsp->wow_flutter != g_last_dsp.wow_flutter ||
            dsp->crackle_level != g_last_dsp.crackle_level ||
            dsp->echo_feedback != g_last_dsp.echo_feedback ||
            dsp->brake_speed != g_last_dsp.brake_speed) {
            sp1_hh_fx_set_tape_params(&g_hh_fx,
                                      dsp->wow_flutter,
                                      dsp->crackle_level,
                                      dsp->echo_feedback,
                                      dsp->brake_speed);
        }

        if (force || dsp->echo_div != g_last_dsp.echo_div) {
            sp1_hh_fx_set_echo_div(&g_hh_fx, (sp1_hh_echo_div_t)dsp->echo_div);
        }

        if (force ||
            dsp->brake_active != g_last_dsp.brake_active ||
            dsp->djfx_active != g_last_dsp.djfx_active ||
            dsp->djfx_div != g_last_dsp.djfx_div ||
            dsp->djfx_pitch != g_last_dsp.djfx_pitch ||
            dsp->echo_throw_active != g_last_dsp.echo_throw_active) {
            sp1_hh_fx_set_live_mfx(&g_hh_fx,
                                   dsp->brake_active,
                                   dsp->djfx_active,
                                   (sp1_hh_djfx_div_t)dsp->djfx_div,
                                   dsp->djfx_pitch,
                                   dsp->echo_throw_active);
        }

        g_last_dsp = *dsp;
        g_dsp_synced = true;
    }
}

void sp1_engine_stop_transport(void) {
    sp1_hh_seq_stop(&g_hh_seq);
    sp1_hh_seq_set_drum_drop(&g_hh_seq, false);
    sp1_clock_set_tempo_bend(&g_hh_seq.clock, 0);
    g_hh_ui.fn_mfx_active = false;
    g_hh_ui.prev_fn_mfx_active = false;
    g_hh_ui.dsp.brake_active = false;
    g_hh_ui.dsp.djfx_active = false;
    g_hh_ui.dsp.drum_drop_active = false;
    g_hh_ui.dsp.echo_throw_active = false;
    sp1_hh_fx_set_live_mfx(&g_hh_fx,
                           false,
                           false,
                           (sp1_hh_djfx_div_t)g_hh_ui.dsp.djfx_div,
                           g_hh_ui.dsp.djfx_pitch,
                           false);
    g_last_dsp = g_hh_ui.dsp;
}

bool sp1_engine_is_running(void) {
    return sp1_hh_seq_is_running(&g_hh_seq);
}

uint8_t sp1_engine_get_master_volume(void) {
    return sp1_hh_ui_get_master_volume(&g_hh_ui);
}

void sp1_engine_step_fallback(uint64_t frame, uint32_t num_frames) {
    sp1_seq_trigger_event_t triggers[SP1_HH_SEQ_MAX_BLOCK_TRIGGERS];
    const uint32_t trig_count = sp1_hh_seq_process_block(&g_hh_seq,
                                                         frame,
                                                         num_frames,
                                                         triggers,
                                                         SP1_HH_SEQ_MAX_BLOCK_TRIGGERS);
    sp1_hh_ui_on_triggers(&g_hh_ui, triggers, trig_count);
}

void sp1_engine_render_block(uint64_t frame,
                             uint32_t num_frames,
                             int16_t *interleaved_stereo,
                             sp1_engine_cycle_fn_t read_cycles,
                             sp1_engine_stage_cycles_t *out_stage) {
    const uint32_t block_frames =
        (num_frames > SP1_AUDIO_BLOCK_FRAMES) ? SP1_AUDIO_BLOCK_FRAMES : num_frames;

    const uint32_t seq_t0 = (read_cycles != NULL) ? read_cycles() : 0U;
    sp1_seq_trigger_event_t triggers[SP1_HH_SEQ_MAX_BLOCK_TRIGGERS];
    const uint32_t trig_count = sp1_hh_seq_process_block(&g_hh_seq,
                                                         frame,
                                                         block_frames,
                                                         triggers,
                                                         SP1_HH_SEQ_MAX_BLOCK_TRIGGERS);
    sp1_hh_ui_on_triggers(&g_hh_ui, triggers, trig_count);
    const uint32_t cyc_seq = (read_cycles != NULL) ? (read_cycles() - seq_t0) : 0U;

    uint32_t block_flags = 0U;
    if (g_hh_synth.kick.active)  { block_flags |= (1U << 0U); }
    if (g_hh_synth.snare.active) { block_flags |= (1U << 1U); }
    if (g_hh_synth.hat.active)   { block_flags |= (1U << 2U); }
    if (g_hh_synth.chord.active) { block_flags |= (1U << 3U); }
    for (uint32_t i = 0U; i < trig_count; ++i) {
        if (triggers[i].track < SP1_HH_NUM_TRACKS) {
            block_flags |= (1U << triggers[i].track);
        }
    }
    /* Bits 6 & 7 are reserved by app/main.cpp (run_ctrl_tick, run_led_tick). */
    if (g_hh_ui.fn_mfx_active)       { block_flags |= (1U << 4U); }
    if (g_hh_ui.dsp.brake_active)    { block_flags |= (1U << 5U); }
    if (g_hh_ui.dsp.djfx_active)     { block_flags |= (1U << 8U); }
    if (g_hh_ui.dsp.drum_drop_active){ block_flags |= (1U << 9U); }
    if (g_hh_ui.dsp.echo_wet > 0.01f){ block_flags |= (1U << 10U); }

    const uint32_t vox_t0 = (read_cycles != NULL) ? read_cycles() : 0U;
    sp1_hh_voices_render_block(&g_hh_synth,
                               triggers,
                               trig_count,
                               g_hh_dry_l,
                               g_hh_dry_r,
                               g_hh_send_l,
                               g_hh_send_r,
                               g_hh_throw_l,
                               g_hh_throw_r,
                               g_hh_duck_env,
                               block_frames);
    const uint32_t cyc_voices = (read_cycles != NULL) ? (read_cycles() - vox_t0) : 0U;

    const uint32_t fx_t0 = (read_cycles != NULL) ? read_cycles() : 0U;
    const uint32_t step_16th_frames = sp1_hh_seq_get_step_frames(&g_hh_seq);
    sp1_hh_fx_process_block(&g_hh_fx,
                            step_16th_frames,
                            g_hh_dry_l,
                            g_hh_dry_r,
                            g_hh_send_l,
                            g_hh_send_r,
                            g_hh_throw_l,
                            g_hh_throw_r,
                            g_hh_duck_env,
                            NULL,
                            NULL,
                            interleaved_stereo,
                            block_frames);
    const uint32_t cyc_fx = (read_cycles != NULL) ? (read_cycles() - fx_t0) : 0U;

    sp1_hh_ui_set_fx_feedback(&g_hh_ui,
                              sp1_hh_fx_get_pump_meter(&g_hh_fx),
                              sp1_hh_fx_get_brake_rate(&g_hh_fx));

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
    if (out_frame != NULL) {
        sp1_hh_ui_render_leds(&g_hh_ui, &g_hh_seq, dt_ms, out_frame);
    }
    if (out_snap != NULL) {
        uint8_t muted = 0U;
        for (uint8_t t = 0U; t < SP1_HH_NUM_TRACKS; ++t) {
            if (g_hh_seq.tracks[t].muted) {
                muted |= (uint8_t)(1U << t);
            }
        }
        out_snap->mode = (uint8_t)g_hh_ui.mode;
        out_snap->seq_running = sp1_hh_seq_is_running(&g_hh_seq) ? 1U : 0U;
        out_snap->overlay_active = g_hh_ui.fn_mfx_active ? 1U : 0U;
        out_snap->aux_state = (uint8_t)((g_hh_ui.dsp.brake_active ? 1U : 0U) |
                                        (g_hh_ui.dsp.djfx_active ? 2U : 0U) |
                                        (g_hh_ui.dsp.drum_drop_active ? 4U : 0U));
        out_snap->muted_mask = muted;
        out_snap->focused_track = g_hh_ui.focused_track;
        out_snap->meter_style = (uint8_t)g_hh_ui.meter_style;
        out_snap->pad = 0U;
        out_snap->volume_hud_ms = g_hh_ui.volume_hud_ms;
        out_snap->mode_toast_ms = g_hh_ui.mode_toast_ms;
        out_snap->battery_toast_ms = g_hh_ui.battery_toast_ms;
        out_snap->meter_ms = g_hh_ui.meter_ms;
    }
}
