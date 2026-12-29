#include "core/engine_api.h"

#include <stddef.h>

#include "core/dub_seq.h"
#include "core/dub_ui_mapper.h"
#include "dsp/dub_delay.h"
#include "dsp/dub_voices.h"
#include "hal/hal_audio.h"

/* Static RAM: ~820 B dub_seq + ~340 B dub_ui + ~656 B dub_synth + ~49,672 B dub_delay = ~51.5 KB */
static sp1_dub_seq_t g_dub_seq;
static sp1_dub_ui_mapper_t g_dub_ui;
static sp1_dub_synth_t g_dub_synth;
static sp1_dub_delay_t g_dub_delay;
static uint8_t g_applied_kit_seq = 0U;
static uint8_t g_applied_purge_seq = 0U;
static sp1_dub_ui_dsp_params_t g_last_dsp;
static uint32_t g_last_bpm_x100 = 0U;
static bool g_dsp_synced = false;

/* Static RAM: 7 * 96 * 4 B = 2,688 B audio callback float block buffers */
static float g_dub_dry_l[SP1_AUDIO_BLOCK_FRAMES];
static float g_dub_dry_r[SP1_AUDIO_BLOCK_FRAMES];
static float g_dub_send_l[SP1_AUDIO_BLOCK_FRAMES];
static float g_dub_send_r[SP1_AUDIO_BLOCK_FRAMES];
static float g_dub_throw_l[SP1_AUDIO_BLOCK_FRAMES];
static float g_dub_throw_r[SP1_AUDIO_BLOCK_FRAMES];
static float g_dub_duck_env[SP1_AUDIO_BLOCK_FRAMES];

const char *sp1_engine_name(void) {
    return "takt-dub";
}

void sp1_engine_init(void) {
    sp1_dub_seq_init(&g_dub_seq);
    sp1_dub_ui_init(&g_dub_ui);
    sp1_dub_voices_init(&g_dub_synth);
    sp1_dub_delay_init(&g_dub_delay);
    g_applied_kit_seq = 0U;
    g_applied_purge_seq = 0U;
    g_last_bpm_x100 = 0U;
    g_dsp_synced = false;
}

void sp1_engine_reset_ui_latch(void) {
    g_dub_ui.initialized = false;
}

void sp1_engine_set_power_state(float battery_0_to_1, bool is_charging, bool usb_present) {
    sp1_dub_ui_set_power_state(&g_dub_ui, battery_0_to_1, is_charging, usb_present);
}

void sp1_engine_poll_ui(const sp1_controls_snapshot_t *snap, uint32_t dt_ms) {
    if (snap == NULL) {
        return;
    }
    const bool was_running = sp1_dub_seq_is_running(&g_dub_seq);
    sp1_dub_ui_update_ex(&g_dub_ui, &g_dub_seq, snap, dt_ms);
    if (was_running && !sp1_dub_seq_is_running(&g_dub_seq)) {
        sp1_dub_voices_release_sub(&g_dub_synth);
    }

    const sp1_dub_ui_dsp_params_t *dsp = sp1_dub_ui_get_dsp_params(&g_dub_ui);
    if (dsp != NULL) {
        bool force = !g_dsp_synced;
        if (dsp->kit_change_seq != g_applied_kit_seq) {
            sp1_dub_voices_load_kit(&g_dub_synth, dsp->active_kit);
            g_applied_kit_seq = dsp->kit_change_seq;
            force = true;
        }

        const uint32_t bpm_x100 = sp1_dub_seq_get_bpm_x100(&g_dub_seq);
        if (force || bpm_x100 != g_last_bpm_x100) {
            sp1_dub_voices_set_bpm(&g_dub_synth, (float)bpm_x100 * 0.01f);
            g_last_bpm_x100 = bpm_x100;
        }
        if (force || dsp->chord_engine != g_last_dsp.chord_engine) {
            sp1_dub_voices_set_chord_engine(&g_dub_synth,
                                            (sp1_dub_chord_engine_t)dsp->chord_engine);
        }
        if (force || dsp->chord_voicing != g_last_dsp.chord_voicing) {
            sp1_dub_voices_set_chord_voicing(&g_dub_synth,
                                             (sp1_dub_voicing_t)dsp->chord_voicing);
        }
        if (force || dsp->chord_inversion != g_last_dsp.chord_inversion) {
            sp1_dub_voices_set_chord_inversion(&g_dub_synth, dsp->chord_inversion);
        }
        if (force || dsp->surface_level != g_last_dsp.surface_level) {
            sp1_dub_voices_set_surface(&g_dub_synth, dsp->surface_level);
        }

        for (uint8_t t = 0U; t < SP1_DUB_NUM_TRACKS; ++t) {
            for (uint8_t p = 0U; p < SP1_DUB_NUM_VOICE_PARAMS; ++p) {
                if (force || dsp->voice_params[t][p] != g_last_dsp.voice_params[t][p]) {
                    sp1_dub_voices_set_voice_param(&g_dub_synth, t, p, dsp->voice_params[t][p]);
                }
            }
            if (force ||
                dsp->track_level[t] != g_last_dsp.track_level[t] ||
                dsp->track_pan[t] != g_last_dsp.track_pan[t] ||
                dsp->track_delay_send[t] != g_last_dsp.track_delay_send[t] ||
                dsp->track_tone[t] != g_last_dsp.track_tone[t]) {
                sp1_dub_voices_set_track_mix(&g_dub_synth,
                                             t,
                                             dsp->track_level[t],
                                             dsp->track_pan[t],
                                             dsp->track_delay_send[t],
                                             dsp->track_tone[t]);
            }
        }

        if (force || dsp->delay_route != g_last_dsp.delay_route) {
            sp1_dub_delay_set_route(&g_dub_delay, (sp1_dub_route_t)dsp->delay_route);
        }
        if (force ||
            dsp->delay_feedback != g_last_dsp.delay_feedback ||
            dsp->delay_cutoff != g_last_dsp.delay_cutoff ||
            dsp->delay_drive_res != g_last_dsp.delay_drive_res ||
            dsp->delay_wet != g_last_dsp.delay_wet) {
            sp1_dub_delay_set_params(&g_dub_delay,
                                     dsp->delay_feedback,
                                     dsp->delay_cutoff,
                                     dsp->delay_drive_res,
                                     dsp->delay_wet);
        }
        if (force ||
            dsp->delay_time != g_last_dsp.delay_time ||
            dsp->delay_free_dragging != g_last_dsp.delay_free_dragging) {
            sp1_dub_delay_set_time(&g_dub_delay, dsp->delay_time, dsp->delay_free_dragging);
        }
        if (force || dsp->delay_ratio_preset != g_last_dsp.delay_ratio_preset) {
            sp1_dub_delay_set_ratio_preset(&g_dub_delay,
                                           (sp1_dub_ratio_preset_t)dsp->delay_ratio_preset);
        }
        if (force || dsp->delay_wow != g_last_dsp.delay_wow) {
            sp1_dub_delay_set_wow(&g_dub_delay, dsp->delay_wow);
        }
        if (force || dsp->delay_throw != g_last_dsp.delay_throw) {
            sp1_dub_delay_set_throw(&g_dub_delay, dsp->delay_throw);
        }
        if (force || dsp->delay_hold_mode != g_last_dsp.delay_hold_mode) {
            sp1_dub_delay_set_hold(&g_dub_delay, (sp1_dub_hold_mode_t)dsp->delay_hold_mode);
        }
        if (force || dsp->delay_hold_speed != g_last_dsp.delay_hold_speed) {
            sp1_dub_delay_set_hold_speed(&g_dub_delay,
                                         (sp1_dub_hold_speed_t)dsp->delay_hold_speed);
        }
        if (force || dsp->delay_reverse != g_last_dsp.delay_reverse) {
            sp1_dub_delay_set_reverse(&g_dub_delay, dsp->delay_reverse);
        }

        if (dsp->delay_purge_seq != g_applied_purge_seq) {
            sp1_dub_delay_trigger_purge(&g_dub_delay);
            g_applied_purge_seq = dsp->delay_purge_seq;
        }

        g_last_dsp = *dsp;
        g_dsp_synced = true;
    }
}

void sp1_engine_stop_transport(void) {
    sp1_dub_seq_stop(&g_dub_seq);
    sp1_dub_voices_release_sub(&g_dub_synth);
}

bool sp1_engine_is_running(void) {
    return sp1_dub_seq_is_running(&g_dub_seq);
}

uint8_t sp1_engine_get_master_volume(void) {
    return sp1_dub_ui_get_master_volume(&g_dub_ui);
}

void sp1_engine_step_fallback(uint64_t frame, uint32_t num_frames) {
    sp1_seq_trigger_event_t triggers[SP1_DUB_SEQ_MAX_BLOCK_TRIGGERS];
    const uint32_t trig_count = sp1_dub_seq_process_block(&g_dub_seq,
                                                          frame,
                                                          num_frames,
                                                          triggers,
                                                          SP1_DUB_SEQ_MAX_BLOCK_TRIGGERS);
    sp1_dub_ui_on_triggers(&g_dub_ui, triggers, trig_count);
}

void sp1_engine_render_block(uint64_t frame,
                             uint32_t num_frames,
                             int16_t *interleaved_stereo,
                             sp1_engine_cycle_fn_t read_cycles,
                             sp1_engine_stage_cycles_t *out_stage) {
    const uint32_t block_frames =
        (num_frames > SP1_AUDIO_BLOCK_FRAMES) ? SP1_AUDIO_BLOCK_FRAMES : num_frames;

    const uint32_t seq_t0 = (read_cycles != NULL) ? read_cycles() : 0U;
    sp1_seq_trigger_event_t triggers[SP1_DUB_SEQ_MAX_BLOCK_TRIGGERS];
    const uint32_t trig_count = sp1_dub_seq_process_block(&g_dub_seq,
                                                          frame,
                                                          block_frames,
                                                          triggers,
                                                          SP1_DUB_SEQ_MAX_BLOCK_TRIGGERS);
    sp1_dub_ui_on_triggers(&g_dub_ui, triggers, trig_count);
    const uint32_t cyc_seq = (read_cycles != NULL) ? (read_cycles() - seq_t0) : 0U;

    uint32_t block_flags = 0U;
    if (g_dub_synth.kick.active) { block_flags |= (1U << 0U); }
    if (g_dub_synth.chord.active) { block_flags |= (1U << 1U); }
    if (g_dub_synth.sub.active) { block_flags |= (1U << 2U); }
    if (g_dub_synth.perc.active) { block_flags |= (1U << 3U); }
    for (uint32_t i = 0U; i < trig_count; ++i) {
        if (triggers[i].track < SP1_DUB_NUM_TRACKS) {
            block_flags |= (1U << triggers[i].track);
        }
    }
    if (g_dub_ui.fn_moves_active) { block_flags |= (1U << 4U); }
    if (g_dub_ui.dsp.delay_hold_mode != 0U) { block_flags |= (1U << 5U); }
    if (g_dub_ui.dsp.delay_reverse) { block_flags |= (1U << 8U); }
    if (g_dub_ui.dsp.delay_wet > 0.01f) { block_flags |= (1U << 9U); }

    const uint32_t vox_t0 = (read_cycles != NULL) ? read_cycles() : 0U;
    sp1_dub_voices_render_block(&g_dub_synth,
                                triggers,
                                trig_count,
                                g_dub_dry_l,
                                g_dub_dry_r,
                                g_dub_send_l,
                                g_dub_send_r,
                                g_dub_throw_l,
                                g_dub_throw_r,
                                g_dub_duck_env,
                                block_frames);
    const uint32_t cyc_voices = (read_cycles != NULL) ? (read_cycles() - vox_t0) : 0U;

    const uint32_t fx_t0 = (read_cycles != NULL) ? read_cycles() : 0U;
    const uint32_t step_16th_frames = sp1_dub_seq_get_step_frames(&g_dub_seq);
    sp1_dub_delay_process_block(&g_dub_delay,
                                step_16th_frames,
                                g_dub_dry_l,
                                g_dub_dry_r,
                                g_dub_send_l,
                                g_dub_send_r,
                                g_dub_throw_l,
                                g_dub_throw_r,
                                g_dub_duck_env,
                                NULL,
                                NULL,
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
    (void)dt_ms;
    float energy[SP1_DUB_DELAY_LINES];
    sp1_dub_delay_get_energy(&g_dub_delay, energy);
    sp1_dub_ui_set_echo_energy(&g_dub_ui, energy);

    if (out_frame != NULL) {
        sp1_dub_ui_render_leds(&g_dub_ui, &g_dub_seq, out_frame);
    }
    if (out_snap != NULL) {
        uint8_t muted_mask = 0U;
        for (uint8_t t = 0U; t < SP1_DUB_NUM_TRACKS; ++t) {
            if (g_dub_seq.tracks[t].muted) {
                muted_mask |= (uint8_t)(1U << t);
            }
        }
        out_snap->mode = (uint8_t)g_dub_ui.mode;
        out_snap->seq_running = sp1_dub_seq_is_running(&g_dub_seq) ? 1U : 0U;
        out_snap->overlay_active = g_dub_ui.fn_moves_active ? 1U : 0U;
        out_snap->aux_state = g_dub_ui.dsp.delay_hold_mode;
        out_snap->muted_mask = muted_mask;
        out_snap->focused_track = g_dub_ui.focused_track;
        out_snap->meter_style = (uint8_t)g_dub_ui.meter_style;
        out_snap->pad = 0U;
        out_snap->volume_hud_ms = g_dub_ui.volume_hud_ms;
        out_snap->mode_toast_ms = g_dub_ui.mode_toast_ms;
        out_snap->battery_toast_ms = g_dub_ui.battery_toast_ms;
        out_snap->meter_ms = g_dub_ui.meter_ms;
    }
}
