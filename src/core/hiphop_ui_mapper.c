#include "core/hiphop_ui_mapper.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static inline float hh_ui_clampf(float x, float lo, float hi) {
    if (x < lo) { return lo; }
    if (x > hi) { return hi; }
    return x;
}

static inline uint8_t hh_ui_clamp_u8(int v) {
    if (v < 0) { return 0U; }
    if (v > 255) { return 255U; }
    return (uint8_t)v;
}

static void hh_ui_latch_faders(sp1_hh_ui_mapper_t *ui, const sp1_controls_snapshot_t *snap) {
    for (uint32_t f = 0U; f < SP1_NUM_FADERS; ++f) {
        ui->mode_entry_raw[f] = (snap != NULL) ? snap->fader_raw[f] : 0U;
        ui->fader_engaged[f] = false;
    }
}

static bool hh_ui_fader_ready(sp1_hh_ui_mapper_t *ui, const sp1_controls_snapshot_t *snap, uint32_t f) {
    if (f >= SP1_NUM_FADERS || snap == NULL) {
        return false;
    }
    if (!ui->fader_engaged[f]) {
        const int diff = (int)snap->fader_raw[f] - (int)ui->mode_entry_raw[f];
        if (abs(diff) >= SP1_HH_UI_FADER_ENGAGE_DELTA) {
            ui->fader_engaged[f] = true;
            ui->last_applied_raw[f] = snap->fader_raw[f];
            return true;
        }
        return false;
    }
    const int d2 = (int)snap->fader_raw[f] - (int)ui->last_applied_raw[f];
    if (abs(d2) >= SP1_FADER_DEADBAND) {
        ui->last_applied_raw[f] = snap->fader_raw[f];
        return true;
    }
    return false;
}

static void hh_ui_show_meter_unbalanced(sp1_hh_ui_mapper_t *ui, float norm, uint32_t ms) {
    ui->meter_style = SP1_HH_METER_UNBALANCED;
    ui->meter_norm = hh_ui_clampf(norm, 0.0f, 1.0f);
    ui->meter_ms = ms;
}

static void hh_ui_show_meter_bipolar(sp1_hh_ui_mapper_t *ui, float bipolar_neg1_to_1, uint32_t ms) {
    ui->meter_style = SP1_HH_METER_MIDDLE_BALANCED;
    ui->meter_bipolar = hh_ui_clampf(bipolar_neg1_to_1, -1.0f, 1.0f);
    ui->meter_ms = ms;
}

static void hh_ui_show_meter_discrete(sp1_hh_ui_mapper_t *ui, uint8_t slot, uint8_t num_slots, uint32_t ms) {
    ui->meter_style = SP1_HH_METER_DISCRETE;
    ui->meter_slot = slot;
    ui->meter_num_slots = (num_slots == 0U) ? 4U : num_slots;
    ui->meter_ms = ms;
}

static void hh_ui_sync_kit_defaults(sp1_hh_ui_mapper_t *ui, uint8_t kit) {
    /* Kit-matched FX & voice starting points */
    static const float kit_comp[SP1_HH_NUM_KITS]    = { 0.36f, 0.58f, 0.30f, 0.44f };
    static const float kit_grit[SP1_HH_NUM_KITS]    = { 0.18f, 0.24f, 0.14f, 0.30f };
    static const float kit_echo[SP1_HH_NUM_KITS]    = { 0.22f, 0.28f, 0.42f, 0.20f };
    static const float kit_wow[SP1_HH_NUM_KITS]     = { 0.22f, 0.42f, 0.52f, 0.20f };
    static const float kit_crackle[SP1_HH_NUM_KITS] = { 0.20f, 0.32f, 0.45f, 0.16f };
    static const uint8_t kit_eng[SP1_HH_NUM_KITS]   = {
        SP1_HH_ENGINE_RHODES, SP1_HH_ENGINE_RHODES, SP1_HH_ENGINE_TAPE_BRASS, SP1_HH_ENGINE_WURLI
    };

    if (kit >= SP1_HH_NUM_KITS) {
        kit = 0U;
    }
    ui->dsp.active_kit = kit;
    ui->dsp.kit_change_seq++;
    ui->dsp.vinyl_comp = kit_comp[kit];
    ui->dsp.isolator = 0.50f;
    ui->dsp.grit = kit_grit[kit];
    ui->dsp.echo_wet = kit_echo[kit];
    ui->dsp.wow_flutter = kit_wow[kit];
    ui->dsp.crackle_level = kit_crackle[kit];
    ui->dsp.chord_engine = kit_eng[kit];

    /* Copy read-only Flash kit defaults directly with zero stack/libm overhead */
    sp1_hh_voices_get_kit_params(kit, ui->dsp.voice_params);
    ui->dsp.root_bass_level = ui->dsp.voice_params[SP1_HH_TRACK_CHORD][2];
}

void sp1_hh_ui_init(sp1_hh_ui_mapper_t *ui) {
    if (ui == NULL) {
        return;
    }
    memset(ui, 0, sizeof(*ui));

    ui->mode = SP1_HH_UI_MODE_VINYL;
    ui->prev_held_track = -1;
    ui->focused_track = 0U;
    ui->battery_level = 1.0f;
    ui->brake_rate = 1.0f;

    ui->dsp.master_volume = SP1_HH_UI_VOLUME_DEFAULT;
    ui->dsp.isolator = 0.50f;
    ui->dsp.echo_feedback = 0.42f;
    ui->dsp.brake_speed = 0.48f;
    ui->dsp.echo_div = SP1_HH_ECHO_DIV_1_8;
    ui->dsp.djfx_div = SP1_HH_DJFX_DIV_1_16;
    ui->dsp.djfx_pitch = 0.92f;
    ui->dsp.stereo_spread = 0.55f;

    static const float def_lvl[4]  = { 0.90f, 0.84f, 0.62f, 0.78f };
    static const float def_pan[4]  = { 0.50f, 0.48f, 0.58f, 0.50f };
    static const float def_send[4] = { 0.00f, 0.24f, 0.18f, 0.36f };
    static const float def_tone[4] = { 0.50f, 0.50f, 0.52f, 0.46f };
    static const float def_duck[4] = { 0.00f, 0.15f, 0.22f, 0.55f };
    for (uint8_t t = 0U; t < SP1_HH_NUM_TRACKS; ++t) {
        ui->dsp.track_level[t] = def_lvl[t];
        ui->dsp.track_pan[t] = def_pan[t];
        ui->dsp.track_echo_send[t] = def_send[t];
        ui->dsp.track_tone[t] = def_tone[t];
        ui->dsp.track_duck[t] = def_duck[t];
    }

    hh_ui_sync_kit_defaults(ui, 0U);
    ui->dsp.kit_change_seq = 0U;
}

void sp1_hh_ui_set_mode(sp1_hh_ui_mapper_t *ui,
                        const sp1_controls_snapshot_t *snap,
                        sp1_hh_ui_mode_t mode) {
    if (ui == NULL || mode >= SP1_HH_UI_MODE_COUNT) {
        return;
    }
    ui->mode = mode;
    ui->mode_toast_ms = SP1_HH_UI_MODE_TOAST_TOTAL_MS;
    hh_ui_latch_faders(ui, snap);
}

sp1_hh_ui_mode_t sp1_hh_ui_get_mode(const sp1_hh_ui_mapper_t *ui) {
    return (ui != NULL) ? ui->mode : SP1_HH_UI_MODE_VINYL;
}

uint8_t sp1_hh_ui_get_master_volume(const sp1_hh_ui_mapper_t *ui) {
    return (ui != NULL) ? ui->dsp.master_volume : SP1_HH_UI_VOLUME_DEFAULT;
}

const sp1_hh_ui_dsp_params_t *sp1_hh_ui_get_dsp_params(const sp1_hh_ui_mapper_t *ui) {
    return (ui != NULL) ? &ui->dsp : NULL;
}

void sp1_hh_ui_set_power_state(sp1_hh_ui_mapper_t *ui,
                               float battery_0_to_1,
                               bool is_charging,
                               bool usb_present) {
    if (ui == NULL) {
        return;
    }
    const bool prev_usb = ui->usb_present;
    ui->battery_level = hh_ui_clampf(battery_0_to_1, 0.0f, 1.0f);
    ui->battery_charging = is_charging;
    ui->usb_present = usb_present;
    if (!ui->power_state_seeded) {
        ui->power_state_seeded = true;
    } else if (usb_present != prev_usb) {
        ui->battery_toast_ms = SP1_HH_UI_BATTERY_TOAST_MS;
    }
}

void sp1_hh_ui_on_triggers(sp1_hh_ui_mapper_t *ui,
                           const sp1_seq_trigger_event_t *triggers,
                           uint32_t trigger_count) {
    if (ui == NULL || triggers == NULL) {
        return;
    }
    for (uint32_t i = 0U; i < trigger_count; ++i) {
        const uint8_t t = triggers[i].track;
        if (t < SP1_HH_NUM_TRACKS) {
            const uint8_t level = triggers[i].accent ? 255U
                                                     : ((triggers[i].velocity < 64U) ? 120U : 200U);
            if (level > ui->track_flash[t]) {
                ui->track_flash[t] = level;
            }
        }
    }
}

void sp1_hh_ui_set_fx_feedback(sp1_hh_ui_mapper_t *ui,
                               float pump_meter,
                               float brake_rate) {
    if (ui == NULL) {
        return;
    }
    ui->pump_meter = hh_ui_clampf(pump_meter, 0.0f, 1.0f);
    ui->brake_rate = hh_ui_clampf(brake_rate, 0.0f, 1.0f);
}

static int8_t hh_ui_find_held_track(uint16_t buttons_down) {
    for (int8_t t = 0; t < (int8_t)SP1_HH_NUM_TRACKS; ++t) {
        if ((buttons_down & SP1_BTN_BIT(t)) != 0U) {
            return t;
        }
    }
    return -1;
}

static void hh_ui_apply_rocker(sp1_hh_ui_mapper_t *ui,
                               sp1_hh_seq_t *seq,
                               int8_t dir,
                               bool is_hold_repeat) {
    if (dir == 0) {
        return;
    }
    switch (ui->mode) {
        case SP1_HH_UI_MODE_VINYL: {
            int next = (int)ui->dsp.echo_div + (int)dir;
            if (next < 0) { next = (int)SP1_HH_ECHO_DIV_COUNT - 1; }
            if (next >= (int)SP1_HH_ECHO_DIV_COUNT) { next = 0; }
            ui->dsp.echo_div = (uint8_t)next;
            hh_ui_show_meter_discrete(ui, ui->dsp.echo_div, SP1_HH_ECHO_DIV_COUNT, SP1_HH_UI_PARAM_METER_ROCKER_MS);
            break;
        }
        case SP1_HH_UI_MODE_CHORD: {
            sp1_hh_seq_transpose_key(seq, dir);
            const float norm = (float)(seq->key_root_midi - 36U) / 36.0f;
            hh_ui_show_meter_unbalanced(ui, norm, SP1_HH_UI_PARAM_METER_ROCKER_MS);
            break;
        }
        case SP1_HH_UI_MODE_GROOVE: {
            const float step = is_hold_repeat ? 0.04f : 0.02f;
            sp1_hh_seq_set_swing(seq, seq->swing + ((float)dir * step));
            const float norm = (seq->swing - SP1_HH_SEQ_SWING_MIN) /
                               (SP1_HH_SEQ_SWING_MAX - SP1_HH_SEQ_SWING_MIN);
            hh_ui_show_meter_unbalanced(ui, norm, SP1_HH_UI_PARAM_METER_ROCKER_MS);
            break;
        }
        case SP1_HH_UI_MODE_MIXER: {
            const uint32_t cur = sp1_hh_seq_get_bpm_x100(seq);
            const uint32_t delta = is_hold_repeat ? SP1_HH_UI_BPM_HOLD_STEP_X100
                                                  : SP1_HH_UI_BPM_FINE_STEP_X100;
            int32_t next = (int32_t)cur + ((int32_t)dir * (int32_t)delta);
            if (next < (int32_t)SP1_HH_UI_BPM_MIN_X100) { next = (int32_t)SP1_HH_UI_BPM_MIN_X100; }
            if (next > (int32_t)SP1_HH_UI_BPM_MAX_X100) { next = (int32_t)SP1_HH_UI_BPM_MAX_X100; }
            sp1_hh_seq_set_bpm_x100(seq, (uint32_t)next);
            const float norm = (float)((uint32_t)next - SP1_HH_UI_BPM_MIN_X100) /
                               (float)(SP1_HH_UI_BPM_MAX_X100 - SP1_HH_UI_BPM_MIN_X100);
            hh_ui_show_meter_unbalanced(ui, norm, SP1_HH_UI_PARAM_METER_ROCKER_MS);
            break;
        }
        case SP1_HH_UI_MODE_KIT: {
            int next = (int)ui->dsp.active_kit + (int)dir;
            if (next < 0) { next = (int)SP1_HH_NUM_KITS - 1; }
            if (next >= (int)SP1_HH_NUM_KITS) { next = 0; }
            sp1_hh_seq_load_kit(seq, (uint8_t)next);
            hh_ui_sync_kit_defaults(ui, (uint8_t)next);
            hh_ui_show_meter_discrete(ui, (uint8_t)next, SP1_HH_NUM_KITS, SP1_HH_UI_PARAM_METER_ROCKER_MS);
            break;
        }
        default:
            break;
    }
}

void sp1_hh_ui_update(sp1_hh_ui_mapper_t *ui,
                      sp1_hh_seq_t *seq,
                      const sp1_controls_snapshot_t *snap) {
    sp1_hh_ui_update_ex(ui, seq, snap, 20U);
}

void sp1_hh_ui_update_ex(sp1_hh_ui_mapper_t *ui,
                         sp1_hh_seq_t *seq,
                         const sp1_controls_snapshot_t *snap,
                         uint32_t dt_ms) {
    if (ui == NULL || seq == NULL || snap == NULL) {
        return;
    }

    if (!ui->initialized) {
        hh_ui_latch_faders(ui, snap);
        ui->initialized = true;
    }

    const uint16_t down = snap->buttons_down;
    const uint16_t pressed = snap->buttons_pressed;
    const uint16_t released = snap->buttons_released;

    /* ── 1. Standalone Vol- / Vol+ Master Volume (zero chords) ──────────── */
    if ((pressed & SP1_BTN_BIT(SP1_BTN_VOL_UP)) != 0U) {
        int v = (int)ui->dsp.master_volume + (int)SP1_HH_UI_VOLUME_STEP;
        if (v > (int)SP1_HH_UI_VOLUME_MAX) { v = (int)SP1_HH_UI_VOLUME_MAX; }
        ui->dsp.master_volume = (uint8_t)v;
        ui->volume_hud_ms = SP1_HH_UI_VOLUME_HUD_MS;
    }
    if ((pressed & SP1_BTN_BIT(SP1_BTN_VOL_DOWN)) != 0U) {
        int v = (int)ui->dsp.master_volume - (int)SP1_HH_UI_VOLUME_STEP;
        if (v < (int)SP1_HH_UI_VOLUME_MIN) { v = (int)SP1_HH_UI_VOLUME_MIN; }
        ui->dsp.master_volume = (uint8_t)v;
        ui->volume_hud_ms = SP1_HH_UI_VOLUME_HUD_MS;
    }

    /* ── 2. Standalone Play / Stop (never chorded due to AIN0 ladder) ───── */
    if ((pressed & SP1_BTN_BIT(SP1_BTN_PLAY)) != 0U) {
        if (sp1_hh_seq_is_running(seq)) {
            sp1_hh_seq_stop(seq);
            ui->dsp.brake_active = false;
            ui->dsp.djfx_active = false;
            ui->dsp.drum_drop_active = false;
            ui->dsp.echo_throw_active = false;
            sp1_hh_seq_set_drum_drop(seq, false);
        } else {
            sp1_hh_seq_start(seq);
        }
    }

    /* ── 3. Function (••): Short-Press Mode Cycle vs SP-404 Live MFX Overlay */
    const bool fn_down = ((down & SP1_BTN_BIT(SP1_BTN_FN)) != 0U);
    const bool fn_pressed = ((pressed & SP1_BTN_BIT(SP1_BTN_FN)) != 0U);
    const bool fn_released = ((released & SP1_BTN_BIT(SP1_BTN_FN)) != 0U);
    const bool seq_running = sp1_hh_seq_is_running(seq);

    if (fn_pressed) {
        ui->fn_held_ms = 0U;
        ui->fn_action_used = false;
    }

    if (fn_down) {
        ui->fn_held_ms += dt_ms;
        if (!seq_running) {
            ui->fn_mfx_active = false;
        } else {
            const bool any_chord_btn =
                ((down & (SP1_BTN_TRACK_MASK | SP1_BTN_BIT(SP1_BTN_RWD) | SP1_BTN_BIT(SP1_BTN_FWD))) != 0U);
            if (ui->fn_held_ms >= SP1_HH_UI_FN_HOLD_MS || any_chord_btn) {
                ui->fn_mfx_active = true;
                ui->fn_action_used = true;
            }
        }
    } else {
        ui->fn_mfx_active = false;
    }

    if (ui->fn_mfx_active != ui->prev_fn_mfx_active) {
        hh_ui_latch_faders(ui, snap);
        ui->prev_fn_mfx_active = ui->fn_mfx_active;
        if (!ui->fn_mfx_active) {
            /* Mark any still-held track pads consumed so releasing Fn before T1-T4 never toggles mute */
            ui->btn_consumed_mask |= (uint16_t)(down & SP1_BTN_TRACK_MASK);
            /* Release all momentary SP-404 Live MFX cleanly */
            ui->dsp.brake_active = false;
            ui->dsp.djfx_active = false;
            ui->dsp.drum_drop_active = false;
            ui->dsp.echo_throw_active = false;
            sp1_hh_seq_set_drum_drop(seq, false);
            sp1_clock_set_tempo_bend(&seq->clock, 0);
        }
    }

    if (fn_released && !ui->fn_action_used && ui->fn_held_ms < SP1_HH_UI_FN_HOLD_MS) {
        const sp1_hh_ui_mode_t next_mode =
            (sp1_hh_ui_mode_t)(((uint32_t)ui->mode + 1U) % SP1_HH_UI_MODE_COUNT);
        sp1_hh_ui_set_mode(ui, snap, next_mode);
    }

    /* ── 4. SP-404 Live MFX Overlay Active ──────────────────────────────── */
    if (ui->fn_mfx_active) {
        ui->btn_consumed_mask |= (uint16_t)(down & SP1_BTN_TRACK_MASK);
        ui->dsp.brake_active = ((down & SP1_BTN_BIT(SP1_BTN_TRACK_1)) != 0U);
        ui->dsp.djfx_active = ((down & SP1_BTN_BIT(SP1_BTN_TRACK_2)) != 0U) && !ui->dsp.brake_active;
        ui->dsp.drum_drop_active = ((down & SP1_BTN_BIT(SP1_BTN_TRACK_3)) != 0U);
        ui->dsp.echo_throw_active = ((down & SP1_BTN_BIT(SP1_BTN_TRACK_4)) != 0U);
        sp1_hh_seq_set_drum_drop(seq, ui->dsp.drum_drop_active);

        /* Turntable +/-6% nudge via Fn + RWD / FWD */
        int8_t bend = 0;
        if ((down & SP1_BTN_BIT(SP1_BTN_FWD)) != 0U) { bend = 1; }
        else if ((down & SP1_BTN_BIT(SP1_BTN_RWD)) != 0U) { bend = -1; }
        sp1_clock_set_tempo_bend(&seq->clock, bend);

        /* Live FX rides: Fn + F1..F4 */
        if (hh_ui_fader_ready(ui, snap, 0U)) {
            const float v = snap->fader_norm[0];
            ui->dsp.brake_speed = v;
            ui->dsp.djfx_pitch = 0.50f + v * 0.50f;
            hh_ui_show_meter_unbalanced(ui, v, SP1_HH_UI_PARAM_METER_FADER_MS);
        }
        if (hh_ui_fader_ready(ui, snap, 1U)) {
            const float v = snap->fader_norm[1];
            ui->dsp.isolator = v;
            hh_ui_show_meter_bipolar(ui, (v - 0.5f) * 2.0f, SP1_HH_UI_PARAM_METER_FADER_MS);
        }
        if (hh_ui_fader_ready(ui, snap, 2U)) {
            const float v = snap->fader_norm[2];
            ui->dsp.grit = v;
            hh_ui_show_meter_unbalanced(ui, v, SP1_HH_UI_PARAM_METER_FADER_MS);
        }
        if (hh_ui_fader_ready(ui, snap, 3U)) {
            const float v = snap->fader_norm[3];
            ui->dsp.vinyl_comp = v;
            ui->dsp.crackle_level = hh_ui_clampf(v * 0.75f, 0.0f, 1.0f);
            hh_ui_show_meter_unbalanced(ui, v, SP1_HH_UI_PARAM_METER_FADER_MS);
        }
        return;
    }

    /* ── 5. Normal Mode Handling: Held Track Shift vs Unshifted ─────────── */
    const int8_t held_track = hh_ui_find_held_track(down);
    if (held_track != ui->prev_held_track) {
        hh_ui_latch_faders(ui, snap);
        if (held_track >= 0) {
            ui->focused_track = (uint8_t)held_track;
        }
        ui->prev_held_track = held_track;
    }

    /* Immediate pad press actions in Mode 2 (MPC Chord Chop Pads) & Mode 5 (Pad Audition) */
    for (uint8_t t = 0U; t < SP1_HH_NUM_TRACKS; ++t) {
        if ((pressed & SP1_BTN_BIT(t)) != 0U) {
            ui->btn_consumed_mask &= (uint16_t)(~SP1_BTN_BIT(t));
            if (ui->mode == SP1_HH_UI_MODE_CHORD) {
                /* Tap T1..T4 -> live MPC chop trigger of Chord 1..4 in active progression! */
                sp1_hh_seq_trigger_chord_slot(seq, t, 120U);
                ui->track_flash[t] = 255U;
                ui->btn_consumed_mask |= SP1_BTN_BIT(t);
            } else if (ui->mode == SP1_HH_UI_MODE_KIT) {
                sp1_hh_seq_trigger_manual(seq, t, 118U);
                ui->track_flash[t] = 255U;
                ui->btn_consumed_mask |= SP1_BTN_BIT(t);
            }
        }
    }

    /* Track fader edits while holding T_x */
    if (held_track >= 0) {
        const uint8_t t = (uint8_t)held_track;
        for (uint32_t f = 0U; f < SP1_NUM_FADERS; ++f) {
            if (!hh_ui_fader_ready(ui, snap, f)) {
                continue;
            }
            ui->btn_consumed_mask |= SP1_BTN_BIT(t);
            const float v = snap->fader_norm[f];

            switch (ui->mode) {
                case SP1_HH_UI_MODE_VINYL:
                    if (f == 0U) {
                        ui->dsp.wow_flutter = v;
                        hh_ui_show_meter_unbalanced(ui, v, SP1_HH_UI_PARAM_METER_FADER_MS);
                    } else if (f == 1U) {
                        ui->dsp.crackle_level = v;
                        hh_ui_show_meter_unbalanced(ui, v, SP1_HH_UI_PARAM_METER_FADER_MS);
                    } else if (f == 2U) {
                        ui->dsp.echo_feedback = v * 0.88f;
                        hh_ui_show_meter_unbalanced(ui, v, SP1_HH_UI_PARAM_METER_FADER_MS);
                    } else {
                        ui->dsp.brake_speed = v;
                        hh_ui_show_meter_unbalanced(ui, v, SP1_HH_UI_PARAM_METER_FADER_MS);
                    }
                    break;

                case SP1_HH_UI_MODE_CHORD:
                    if (f == 0U) {
                        uint8_t eng = (uint8_t)(v * (float)SP1_HH_ENGINE_COUNT);
                        if (eng >= SP1_HH_ENGINE_COUNT) { eng = SP1_HH_ENGINE_COUNT - 1U; }
                        ui->dsp.chord_engine = eng;
                        hh_ui_show_meter_discrete(ui, eng, SP1_HH_ENGINE_COUNT, SP1_HH_UI_PARAM_METER_FADER_MS);
                    } else if (f == 1U) {
                        ui->dsp.root_bass_level = v;
                        ui->dsp.voice_params[SP1_HH_TRACK_CHORD][2] = v;
                        hh_ui_show_meter_unbalanced(ui, v, SP1_HH_UI_PARAM_METER_FADER_MS);
                    } else if (f == 2U) {
                        uint8_t rhy = (uint8_t)(v * (float)SP1_HH_CHORD_RHYTHM_COUNT);
                        if (rhy >= SP1_HH_CHORD_RHYTHM_COUNT) { rhy = SP1_HH_CHORD_RHYTHM_COUNT - 1U; }
                        sp1_hh_seq_set_chord_rhythm(seq, (sp1_hh_chord_rhythm_t)rhy);
                        hh_ui_show_meter_discrete(ui, rhy, SP1_HH_CHORD_RHYTHM_COUNT, SP1_HH_UI_PARAM_METER_FADER_MS);
                    } else {
                        ui->dsp.stereo_spread = v;
                        hh_ui_show_meter_unbalanced(ui, v, SP1_HH_UI_PARAM_METER_FADER_MS);
                    }
                    break;

                case SP1_HH_UI_MODE_GROOVE:
                    if (f == 0U) {
                        /* Dilla micro-timing drag [-35..+35 ms] */
                        const float nudge = (v - 0.5f) * 2.0f * SP1_HH_SEQ_NUDGE_MAX_MS;
                        sp1_hh_seq_set_track_nudge_ms(seq, t, nudge);
                        hh_ui_show_meter_bipolar(ui, (v - 0.5f) * 2.0f, SP1_HH_UI_PARAM_METER_FADER_MS);
                    } else if (f == 1U) {
                        sp1_hh_seq_set_track_ghost_prob(seq, t, v);
                        hh_ui_show_meter_unbalanced(ui, v, SP1_HH_UI_PARAM_METER_FADER_MS);
                    } else if (f == 2U) {
                        const uint8_t rot = (uint8_t)(v * 15.0f + 0.5f);
                        sp1_hh_seq_set_track_rotation(seq, t, rot);
                        hh_ui_show_meter_unbalanced(ui, v, SP1_HH_UI_PARAM_METER_FADER_MS);
                    } else {
                        const uint8_t len = (uint8_t)(1.0f + v * 31.0f + 0.5f);
                        sp1_hh_seq_set_track_steps(seq, t, len);
                        hh_ui_show_meter_unbalanced(ui, v, SP1_HH_UI_PARAM_METER_FADER_MS);
                    }
                    break;

                case SP1_HH_UI_MODE_MIXER:
                    if (f == 0U) {
                        ui->dsp.track_tone[t] = v;
                        hh_ui_show_meter_bipolar(ui, (v - 0.5f) * 2.0f, SP1_HH_UI_PARAM_METER_FADER_MS);
                    } else if (f == 1U) {
                        ui->dsp.track_pan[t] = v;
                        hh_ui_show_meter_bipolar(ui, (v - 0.5f) * 2.0f, SP1_HH_UI_PARAM_METER_FADER_MS);
                    } else if (f == 2U) {
                        ui->dsp.track_echo_send[t] = v;
                        hh_ui_show_meter_unbalanced(ui, v, SP1_HH_UI_PARAM_METER_FADER_MS);
                    } else {
                        ui->dsp.track_duck[t] = v;
                        hh_ui_show_meter_unbalanced(ui, v, SP1_HH_UI_PARAM_METER_FADER_MS);
                    }
                    break;

                case SP1_HH_UI_MODE_KIT:
                    /* Deep 4-param voice edit (p0..p3 for held track) */
                    ui->dsp.voice_params[t][f] = v;
                    if (t == SP1_HH_TRACK_CHORD && f == 2U) {
                        ui->dsp.root_bass_level = v;
                    }
                    hh_ui_show_meter_unbalanced(ui, v, SP1_HH_UI_PARAM_METER_FADER_MS);
                    break;

                default:
                    break;
            }
        }
    } else {
        /* Unshifted fader edits (F1..F4) */
        for (uint32_t f = 0U; f < SP1_NUM_FADERS; ++f) {
            if (!hh_ui_fader_ready(ui, snap, f)) {
                continue;
            }
            const float v = snap->fader_norm[f];

            switch (ui->mode) {
                case SP1_HH_UI_MODE_VINYL:
                    if (f == 0U) {
                        ui->dsp.vinyl_comp = v;
                        hh_ui_show_meter_unbalanced(ui, v, SP1_HH_UI_PARAM_METER_FADER_MS);
                    } else if (f == 1U) {
                        ui->dsp.isolator = v;
                        hh_ui_show_meter_bipolar(ui, (v - 0.5f) * 2.0f, SP1_HH_UI_PARAM_METER_FADER_MS);
                    } else if (f == 2U) {
                        ui->dsp.grit = v;
                        hh_ui_show_meter_unbalanced(ui, v, SP1_HH_UI_PARAM_METER_FADER_MS);
                    } else {
                        ui->dsp.echo_wet = v;
                        hh_ui_show_meter_unbalanced(ui, v, SP1_HH_UI_PARAM_METER_FADER_MS);
                    }
                    break;

                case SP1_HH_UI_MODE_CHORD:
                    if (f == 0U) {
                        ui->dsp.voice_params[SP1_HH_TRACK_CHORD][0] = v;
                        hh_ui_show_meter_unbalanced(ui, v, SP1_HH_UI_PARAM_METER_FADER_MS);
                    } else if (f == 1U) {
                        ui->dsp.voice_params[SP1_HH_TRACK_CHORD][1] = v;
                        hh_ui_show_meter_unbalanced(ui, v, SP1_HH_UI_PARAM_METER_FADER_MS);
                    } else if (f == 2U) {
                        /* Key root C3..B3 (48..59) */
                        uint8_t sem = (uint8_t)(v * 11.99f);
                        if (sem > 11U) { sem = 11U; }
                        sp1_hh_seq_set_key_root(seq, (uint8_t)(48U + sem));
                        hh_ui_show_meter_unbalanced(ui, v, SP1_HH_UI_PARAM_METER_FADER_MS);
                    } else {
                        uint8_t prog = (uint8_t)(v * (float)SP1_HH_PROG_COUNT);
                        if (prog >= SP1_HH_PROG_COUNT) { prog = SP1_HH_PROG_COUNT - 1U; }
                        sp1_hh_seq_set_progression(seq, (sp1_hh_progression_t)prog);
                        hh_ui_show_meter_discrete(ui, prog, SP1_HH_PROG_COUNT, SP1_HH_UI_PARAM_METER_FADER_MS);
                    }
                    break;

                case SP1_HH_UI_MODE_GROOVE:
                    sp1_hh_seq_set_track_density(seq, (uint8_t)f, v);
                    hh_ui_show_meter_unbalanced(ui, v, SP1_HH_UI_PARAM_METER_FADER_MS);
                    break;

                case SP1_HH_UI_MODE_MIXER:
                    ui->dsp.track_level[f] = v * 1.15f;
                    hh_ui_show_meter_unbalanced(ui, v, SP1_HH_UI_PARAM_METER_FADER_MS);
                    break;

                case SP1_HH_UI_MODE_KIT:
                    /* Quick voice macros: F1 Kick<->808, F2 Snare Morph, F3 Hat<->Shaker, F4 Chord Warmth */
                    if (f == 0U) {
                        ui->dsp.voice_params[SP1_HH_TRACK_KICK][0] = v;
                    } else if (f == 1U) {
                        ui->dsp.voice_params[SP1_HH_TRACK_SNARE][3] = v;
                    } else if (f == 2U) {
                        ui->dsp.voice_params[SP1_HH_TRACK_HAT][2] = v;
                    } else {
                        ui->dsp.voice_params[SP1_HH_TRACK_CHORD][3] = v;
                    }
                    hh_ui_show_meter_unbalanced(ui, v, SP1_HH_UI_PARAM_METER_FADER_MS);
                    break;

                default:
                    break;
            }
        }
    }

    /* Release-on-tap Mute Toggle in Modes 1, 3, 4 (when pad wasn't used as shift modifier) */
    if (ui->mode == SP1_HH_UI_MODE_VINYL ||
        ui->mode == SP1_HH_UI_MODE_GROOVE ||
        ui->mode == SP1_HH_UI_MODE_MIXER) {
        for (uint8_t t = 0U; t < SP1_HH_NUM_TRACKS; ++t) {
            if ((released & SP1_BTN_BIT(t)) != 0U) {
                if ((ui->btn_consumed_mask & SP1_BTN_BIT(t)) == 0U) {
                    (void)sp1_hh_seq_toggle_track_muted(seq, t);
                }
                ui->btn_consumed_mask &= (uint16_t)(~SP1_BTN_BIT(t));
            }
        }
    }

    /* ── 6. RWD (<<) / FWD (>>) Rocker Handling with Hold-Repeat ─────────── */
    const bool rwd_p = ((pressed & SP1_BTN_BIT(SP1_BTN_RWD)) != 0U);
    const bool fwd_p = ((pressed & SP1_BTN_BIT(SP1_BTN_FWD)) != 0U);
    const bool rwd_d = ((down & SP1_BTN_BIT(SP1_BTN_RWD)) != 0U);
    const bool fwd_d = ((down & SP1_BTN_BIT(SP1_BTN_FWD)) != 0U);

    if (rwd_p) {
        hh_ui_apply_rocker(ui, seq, -1, false);
        ui->rocker_hold_ms = 0U;
        ui->rocker_repeat_ms = 0U;
    } else if (fwd_p) {
        hh_ui_apply_rocker(ui, seq, 1, false);
        ui->rocker_hold_ms = 0U;
        ui->rocker_repeat_ms = 0U;
    } else if (rwd_d != fwd_d) {
        ui->rocker_hold_ms += dt_ms;
        if (ui->rocker_hold_ms >= SP1_HH_UI_ROCKER_HOLD_DELAY_MS) {
            ui->rocker_repeat_ms += dt_ms;
            if (ui->rocker_repeat_ms >= SP1_HH_UI_ROCKER_REPEAT_MS) {
                ui->rocker_repeat_ms = 0U;
                hh_ui_apply_rocker(ui, seq, fwd_d ? 1 : -1, true);
            }
        }
    } else {
        ui->rocker_hold_ms = 0U;
        ui->rocker_repeat_ms = 0U;
    }
}

static void hh_ui_render_meter(const sp1_hh_ui_mapper_t *ui, uint8_t out[4]) {
    memset(out, 0, 4U);
    if (ui->meter_style == SP1_HH_METER_UNBALANCED) {
        const float scaled = ui->meter_norm * 4.0f;
        for (uint32_t i = 0U; i < 4U; ++i) {
            const float fill = hh_ui_clampf(scaled - (float)i, 0.0f, 1.0f);
            out[i] = hh_ui_clamp_u8((int)(fill * 255.0f));
        }
    } else if (ui->meter_style == SP1_HH_METER_MIDDLE_BALANCED) {
        const float b = ui->meter_bipolar;
        if (fabsf(b) < 0.08f) {
            out[1] = 160U;
            out[2] = 160U;
        } else if (b < 0.0f) {
            const float mag = hh_ui_clampf(-b * 2.0f, 0.0f, 2.0f);
            out[1] = hh_ui_clamp_u8((int)(hh_ui_clampf(mag, 0.0f, 1.0f) * 255.0f));
            out[0] = hh_ui_clamp_u8((int)(hh_ui_clampf(mag - 1.0f, 0.0f, 1.0f) * 255.0f));
        } else {
            const float mag = hh_ui_clampf(b * 2.0f, 0.0f, 2.0f);
            out[2] = hh_ui_clamp_u8((int)(hh_ui_clampf(mag, 0.0f, 1.0f) * 255.0f));
            out[3] = hh_ui_clamp_u8((int)(hh_ui_clampf(mag - 1.0f, 0.0f, 1.0f) * 255.0f));
        }
    } else if (ui->meter_style == SP1_HH_METER_DISCRETE) {
        const uint8_t s = ui->meter_slot;
        if (s < 4U) {
            out[s] = 255U;
        } else {
            /* Slots 4..5 wrap cleanly as dual-LED indicator (LED0 + LED(s-3)) */
            out[0] = 255U;
            out[(s - 3U) & 3U] = 255U;
        }
    }
}

void sp1_hh_ui_render_leds(sp1_hh_ui_mapper_t *ui,
                           const sp1_hh_seq_t *seq,
                           uint32_t dt_ms,
                           sp1_led_frame_t *out_frame) {
    if (ui == NULL || seq == NULL || out_frame == NULL) {
        return;
    }
    memset(out_frame, 0, sizeof(*out_frame));

    ui->anim_phase_ms += dt_ms;
    if (ui->volume_hud_ms > dt_ms) { ui->volume_hud_ms -= dt_ms; } else { ui->volume_hud_ms = 0U; }
    if (ui->mode_toast_ms > dt_ms) { ui->mode_toast_ms -= dt_ms; } else { ui->mode_toast_ms = 0U; }
    if (ui->battery_toast_ms > dt_ms) { ui->battery_toast_ms -= dt_ms; } else { ui->battery_toast_ms = 0U; }
    if (ui->meter_ms > dt_ms) { ui->meter_ms -= dt_ms; } else { ui->meter_ms = 0U; ui->meter_style = SP1_HH_METER_NONE; }

    /* Smooth flash decay (~150 ms) */
    const uint32_t decay = (dt_ms * 2U) + 4U;
    for (uint32_t t = 0U; t < SP1_HH_NUM_TRACKS; ++t) {
        ui->track_flash[t] = (ui->track_flash[t] > decay) ? (uint8_t)(ui->track_flash[t] - decay) : 0U;
    }

    /* ── 4 Track LEDs (PWM2) ────────────────────────────────────────────── */
    if (ui->meter_ms > 0U && ui->meter_style != SP1_HH_METER_NONE) {
        hh_ui_render_meter(ui, out_frame->track);
    } else if (ui->fn_mfx_active) {
        if (ui->dsp.brake_active) {
            /* Vinyl Brake collapsing spin-down bar proportional to brake_rate */
            const float bar = ui->brake_rate * 4.0f;
            for (uint32_t i = 0U; i < 4U; ++i) {
                const float f = hh_ui_clampf(bar - (float)i, 0.0f, 1.0f);
                out_frame->track[i] = hh_ui_clamp_u8((int)(f * 255.0f));
            }
        } else if (ui->dsp.djfx_active) {
            /* Rapid DJFX strobe across Track LEDs */
            const uint32_t step = (ui->anim_phase_ms / 45U) & 3U;
            out_frame->track[step] = 255U;
            out_frame->track[(step + 2U) & 3U] = 96U;
        } else if (ui->dsp.drum_drop_active) {
            /* Drum Drop: T1..T3 dark, T4 chords bright beacon */
            out_frame->track[3] = 255U;
        } else if (ui->dsp.echo_throw_active) {
            /* Echo Throw ripple */
            const uint32_t step = (ui->anim_phase_ms / 70U) & 3U;
            for (uint32_t i = 0U; i < 4U; ++i) {
                out_frame->track[i] = (i == step) ? 255U : 80U;
            }
        } else {
            /* Ready SP-404 MFX overlay shimmer */
            for (uint32_t i = 0U; i < 4U; ++i) {
                out_frame->track[i] = 72U;
            }
        }
    } else if (ui->mode == SP1_HH_UI_MODE_CHORD) {
        /* Highlight active 4-bar chord slot (0..3) + manual chop flashes */
        for (uint32_t i = 0U; i < 4U; ++i) {
            const uint8_t base = (i == seq->active_chord_bar) ? 140U : 20U;
            out_frame->track[i] = (ui->track_flash[i] > base) ? ui->track_flash[i] : base;
        }
    } else {
        /* Mode 1 VINYL & others: Trigger flashes + SP-303 pump warmth glow */
        const uint8_t pump_glow = (ui->mode == SP1_HH_UI_MODE_VINYL)
                                      ? hh_ui_clamp_u8((int)(ui->pump_meter * 95.0f))
                                      : 0U;
        for (uint32_t t = 0U; t < SP1_HH_NUM_TRACKS; ++t) {
            const uint8_t idle = seq->tracks[t].muted ? 6U : (uint8_t)(28U + pump_glow);
            out_frame->track[t] = (ui->track_flash[t] > idle) ? ui->track_flash[t] : idle;
        }
    }

    /* ── 4 Side LEDs (PWM3): Proven 5-tier priority stack ───────────────── */
    if (ui->volume_hud_ms > 0U) {
        const float norm = (float)ui->dsp.master_volume / 127.0f;
        const float scaled = norm * 4.0f;
        for (uint32_t i = 0U; i < 4U; ++i) {
            const float f = hh_ui_clampf(scaled - (float)i, 0.0f, 1.0f);
            out_frame->play[i] = hh_ui_clamp_u8((int)(f * 255.0f));
        }
    } else if (ui->mode_toast_ms > 0U) {
        bool on = true;
        const uint32_t elapsed = SP1_HH_UI_MODE_TOAST_TOTAL_MS - ui->mode_toast_ms;
        if (elapsed >= SP1_HH_UI_MODE_TOAST_SOLID_MS) {
            const uint32_t blink_idx = (elapsed - SP1_HH_UI_MODE_TOAST_SOLID_MS) / SP1_HH_UI_MODE_TOAST_BLINK_MS;
            on = ((blink_idx & 1U) == 0U);
        }
        if (on) {
            if (ui->mode < 4U) {
                out_frame->play[ui->mode] = 255U;
            } else {
                /* Mode 5 (KIT & VOICE): LEDs 1 + 4 */
                out_frame->play[0] = 255U;
                out_frame->play[3] = 255U;
            }
        }
    } else if (sp1_hh_seq_is_running(seq)) {
        /* Quarter-note beat chaser + dim active-mode anchor */
        if (ui->mode < 4U) {
            out_frame->play[ui->mode] = 24U;
        } else {
            out_frame->play[0] = 24U;
            out_frame->play[3] = 24U;
        }
        out_frame->play[seq->last_beat_step & 3U] = 200U;
    } else if (ui->battery_toast_ms > 0U) {
        const float scaled = ui->battery_level * 4.0f;
        for (uint32_t i = 0U; i < 4U; ++i) {
            const float f = hh_ui_clampf(scaled - (float)i, 0.0f, 1.0f);
            out_frame->play[i] = hh_ui_clamp_u8((int)(f * 220.0f));
        }
    } else {
        /* Idle: dim active-mode indicator */
        if (ui->mode < 4U) {
            out_frame->play[ui->mode] = 36U;
        } else {
            out_frame->play[0] = 36U;
            out_frame->play[3] = 36U;
        }
    }
}
