#include "core/dub_ui_mapper.h"

#include <stddef.h>
#include <string.h>

/* Built-in Dub Kit DSP presets mirroring dub_voices.c + dub_delay defaults */
static const float k_ui_kit_voice_params[SP1_DUB_NUM_KITS][SP1_DUB_NUM_TRACKS][SP1_DUB_NUM_VOICE_PARAMS] = {
    /* Kit 0: Warm Berlin */
    {
        { 0.35f, 0.55f, 0.38f, 0.30f },
        { 0.38f, 0.45f, 0.48f, 0.10f },
        { 0.28f, 0.55f, 0.25f, 0.55f },
        { 0.48f, 0.15f, 0.32f, 0.55f }
    },
    /* Kit 1: Underwater */
    {
        { 0.25f, 0.65f, 0.22f, 0.18f },
        { 0.30f, 0.60f, 0.58f, 0.62f },
        { 0.18f, 0.72f, 0.42f, 0.48f },
        { 0.40f, 0.85f, 0.42f, 0.40f }
    },
    /* Kit 2: Tape Dubplate */
    {
        { 0.45f, 0.48f, 0.55f, 0.48f },
        { 0.44f, 0.50f, 0.52f, 0.88f },
        { 0.45f, 0.50f, 0.35f, 0.62f },
        { 0.52f, 0.48f, 0.30f, 0.65f }
    },
    /* Kit 3: Industrial */
    {
        { 0.52f, 0.42f, 0.78f, 0.78f },
        { 0.50f, 0.35f, 0.65f, 0.35f },
        { 0.65f, 0.44f, 0.20f, 0.70f },
        { 0.62f, 0.55f, 0.25f, 0.75f }
    }
};

static const uint8_t k_ui_kit_route[SP1_DUB_NUM_KITS] = {
    (uint8_t)SP1_DUB_ROUTE_CHAIN,
    (uint8_t)SP1_DUB_ROUTE_MATRIX,
    (uint8_t)SP1_DUB_ROUTE_PING_PONG,
    (uint8_t)SP1_DUB_ROUTE_STEREO_PARALLEL
};

static const uint8_t k_ui_kit_voicing[SP1_DUB_NUM_KITS] = {
    (uint8_t)SP1_DUB_VOICING_MIN7,
    (uint8_t)SP1_DUB_VOICING_MIN9,
    (uint8_t)SP1_DUB_VOICING_SUS4,
    (uint8_t)SP1_DUB_VOICING_QUARTAL
};

static const uint8_t k_ui_kit_engine[SP1_DUB_NUM_KITS] = {
    (uint8_t)SP1_DUB_ENGINE_VA_SAW,
    (uint8_t)SP1_DUB_ENGINE_ORGAN,
    (uint8_t)SP1_DUB_ENGINE_WAVEFOLD,
    (uint8_t)SP1_DUB_ENGINE_FM_GLASS
};

static const float k_ui_kit_surface[SP1_DUB_NUM_KITS] = {
    0.22f, 0.30f, 0.55f, 0.18f
};

static inline float clamp01_ui(float x) {
    if (x < 0.0f) {
        return 0.0f;
    }
    if (x > 1.0f) {
        return 1.0f;
    }
    return x;
}

static inline uint8_t clamp_u8(int32_t x) {
    if (x < 0) {
        return 0U;
    }
    if (x > 255) {
        return 255U;
    }
    return (uint8_t)x;
}

static void latch_faders(sp1_dub_ui_mapper_t *ui, const sp1_controls_snapshot_t *snap) {
    for (uint8_t i = 0U; i < SP1_NUM_FADERS; ++i) {
        ui->mode_entry_raw[i] = (snap != NULL) ? snap->fader_raw[i] : 0U;
        ui->last_applied_raw[i] = ui->mode_entry_raw[i];
        ui->fader_engaged[i] = false;
    }
}

static bool fader_moved(sp1_dub_ui_mapper_t *ui,
                        const sp1_controls_snapshot_t *snap,
                        uint8_t idx) {
    const int32_t raw = (int32_t)snap->fader_raw[idx];
    if (!ui->fader_engaged[idx]) {
        int32_t delta = raw - (int32_t)ui->mode_entry_raw[idx];
        if (delta < 0) {
            delta = -delta;
        }
        if (delta < SP1_DUB_UI_FADER_ENGAGE_DELTA) {
            return false;
        }
        ui->fader_engaged[idx] = true;
        ui->last_applied_raw[idx] = snap->fader_raw[idx];
        return true;
    }

    int32_t step = raw - (int32_t)ui->last_applied_raw[idx];
    if (step < 0) {
        step = -step;
    }
    if (step < SP1_FADER_DEADBAND) {
        return false;
    }
    ui->last_applied_raw[idx] = snap->fader_raw[idx];
    return true;
}

static void set_meter_unbalanced(sp1_dub_ui_mapper_t *ui, float norm, uint32_t ms) {
    ui->meter_style = SP1_DUB_METER_UNBALANCED;
    ui->meter_norm = clamp01_ui(norm);
    ui->meter_ms = ms;
}

static void set_meter_bipolar(sp1_dub_ui_mapper_t *ui, float bipolar, uint32_t ms) {
    ui->meter_style = SP1_DUB_METER_MIDDLE_BALANCED;
    if (bipolar < -1.0f) {
        bipolar = -1.0f;
    } else if (bipolar > 1.0f) {
        bipolar = 1.0f;
    }
    ui->meter_bipolar = bipolar;
    ui->meter_ms = ms;
}

static void set_meter_base2(sp1_dub_ui_mapper_t *ui, uint32_t val, uint32_t ms) {
    ui->meter_style = SP1_DUB_METER_BASE2;
    ui->meter_int = val;
    ui->meter_ms = ms;
}

static void set_meter_discrete(sp1_dub_ui_mapper_t *ui, uint8_t slot, uint8_t total, uint32_t ms) {
    ui->meter_style = SP1_DUB_METER_DISCRETE;
    ui->meter_slot = slot;
    ui->meter_num_slots = total;
    ui->meter_ms = ms;
}

static int8_t find_held_track(uint16_t buttons_down) {
    for (uint8_t t = 0U; t < SP1_DUB_NUM_TRACKS; ++t) {
        if ((buttons_down & SP1_BTN_BIT(SP1_BTN_TRACK_1 + t)) != 0U) {
            return (int8_t)t;
        }
    }
    return -1;
}

static void apply_kit_to_ui(sp1_dub_ui_mapper_t *ui, sp1_dub_seq_t *seq, uint8_t kit_idx) {
    if (kit_idx >= SP1_DUB_NUM_KITS) {
        kit_idx = 0U;
    }
    ui->dsp.active_kit = kit_idx;
    ui->dsp.kit_change_seq++;
    ui->dsp.delay_route = k_ui_kit_route[kit_idx];
    ui->dsp.chord_voicing = k_ui_kit_voicing[kit_idx];
    ui->dsp.chord_engine = k_ui_kit_engine[kit_idx];
    ui->dsp.surface_level = k_ui_kit_surface[kit_idx];
    for (uint8_t t = 0U; t < SP1_DUB_NUM_TRACKS; ++t) {
        for (uint8_t p = 0U; p < SP1_DUB_NUM_VOICE_PARAMS; ++p) {
            ui->dsp.voice_params[t][p] = k_ui_kit_voice_params[kit_idx][t][p];
        }
    }
    if (seq != NULL) {
        sp1_dub_seq_load_kit(seq, kit_idx);
    }
}

void sp1_dub_ui_init(sp1_dub_ui_mapper_t *ui) {
    if (ui == NULL) {
        return;
    }
    memset(ui, 0, sizeof(*ui));

    ui->mode = SP1_DUB_UI_MODE_DUB;
    ui->prev_held_track = -1;
    ui->focused_track = 0U;

    ui->dsp.delay_feedback = 0.52f;
    ui->dsp.delay_cutoff = 0.62f;
    ui->dsp.delay_drive_res = 0.30f;
    ui->dsp.delay_wet = 0.48f;
    ui->dsp.delay_time = 0.55f;
    ui->dsp.delay_route = (uint8_t)SP1_DUB_ROUTE_CHAIN;
    ui->dsp.delay_ratio_preset = (uint8_t)SP1_DUB_RATIO_CLASSIC;
    ui->dsp.delay_hold_mode = (uint8_t)SP1_DUB_HOLD_OFF;
    ui->dsp.delay_hold_speed = (uint8_t)SP1_DUB_SPEED_1X;
    ui->dsp.delay_wow = 0.25f;
    ui->dsp.master_volume = SP1_DUB_UI_VOLUME_DEFAULT;

    ui->dsp.track_level[0] = 0.90f;
    ui->dsp.track_level[1] = 0.82f;
    ui->dsp.track_level[2] = 0.85f;
    ui->dsp.track_level[3] = 0.76f;

    ui->dsp.track_pan[0] = 0.50f;
    ui->dsp.track_pan[1] = 0.50f;
    ui->dsp.track_pan[2] = 0.50f;
    ui->dsp.track_pan[3] = 0.54f;

    ui->dsp.track_delay_send[0] = 0.04f;
    ui->dsp.track_delay_send[1] = 0.58f;
    ui->dsp.track_delay_send[2] = 0.00f;
    ui->dsp.track_delay_send[3] = 0.45f;

    for (uint8_t t = 0U; t < SP1_DUB_NUM_TRACKS; ++t) {
        ui->dsp.track_tone[t] = 0.50f;
    }

    apply_kit_to_ui(ui, NULL, 0U);
    ui->dsp.kit_change_seq = 0U;
}

void sp1_dub_ui_set_mode(sp1_dub_ui_mapper_t *ui,
                         const sp1_controls_snapshot_t *snap,
                         sp1_dub_ui_mode_t mode) {
    if (ui == NULL) {
        return;
    }
    if ((uint32_t)mode >= (uint32_t)SP1_DUB_UI_MODE_COUNT) {
        mode = SP1_DUB_UI_MODE_DUB;
    }
    ui->mode = mode;
    ui->mode_toast_ms = SP1_DUB_UI_MODE_TOAST_TOTAL_MS;
    ui->meter_ms = 0U;
    latch_faders(ui, snap);
}

sp1_dub_ui_mode_t sp1_dub_ui_get_mode(const sp1_dub_ui_mapper_t *ui) {
    if (ui == NULL) {
        return SP1_DUB_UI_MODE_DUB;
    }
    return ui->mode;
}

void sp1_dub_ui_set_power_state(sp1_dub_ui_mapper_t *ui,
                                float battery_0_to_1,
                                bool is_charging,
                                bool usb_present) {
    if (ui == NULL) {
        return;
    }
    ui->battery_level = clamp01_ui(battery_0_to_1);
    const bool changed = (!ui->power_state_seeded) ||
                         (ui->usb_present != usb_present) ||
                         (ui->battery_charging != is_charging);
    ui->battery_charging = is_charging;
    ui->usb_present = usb_present;
    ui->power_state_seeded = true;
    if (changed) {
        ui->battery_toast_ms = SP1_DUB_UI_BATTERY_TOAST_MS;
    }
}

void sp1_dub_ui_set_echo_energy(sp1_dub_ui_mapper_t *ui,
                                const float energy[SP1_DUB_DELAY_LINES]) {
    if (ui == NULL || energy == NULL) {
        return;
    }
    for (uint32_t i = 0U; i < SP1_DUB_DELAY_LINES; ++i) {
        ui->echo_energy[i] = clamp01_ui(energy[i]);
    }
}

void sp1_dub_ui_on_triggers(sp1_dub_ui_mapper_t *ui,
                            const sp1_seq_trigger_event_t *triggers,
                            uint32_t num_triggers) {
    if (ui == NULL || triggers == NULL) {
        return;
    }
    for (uint32_t i = 0U; i < num_triggers; ++i) {
        const uint8_t t = triggers[i].track;
        if (t < SP1_DUB_NUM_TRACKS) {
            const uint8_t val = triggers[i].accent ? 255U : 200U;
            if (val > ui->track_flash[t]) {
                ui->track_flash[t] = val;
            }
        }
    }
}

const sp1_dub_ui_dsp_params_t *sp1_dub_ui_get_dsp_params(const sp1_dub_ui_mapper_t *ui) {
    return (ui != NULL) ? &ui->dsp : NULL;
}

uint8_t sp1_dub_ui_get_master_volume(const sp1_dub_ui_mapper_t *ui) {
    return (ui != NULL) ? ui->dsp.master_volume : SP1_DUB_UI_VOLUME_DEFAULT;
}

bool sp1_dub_ui_is_dub_moves_active(const sp1_dub_ui_mapper_t *ui) {
    return (ui != NULL) ? ui->fn_moves_active : false;
}

bool sp1_dub_ui_poweroff_requested(const sp1_dub_ui_mapper_t *ui) {
    return (ui != NULL) ? ui->poweroff_requested : false;
}

void sp1_dub_ui_update(sp1_dub_ui_mapper_t *ui,
                       sp1_dub_seq_t *seq,
                       const sp1_controls_snapshot_t *snap) {
    sp1_dub_ui_update_ex(ui, seq, snap, 20U);
}

static void handle_dub_moves_overlay(sp1_dub_ui_mapper_t *ui,
                                     sp1_dub_seq_t *seq,
                                     const sp1_controls_snapshot_t *snap,
                                     uint32_t dt_ms) {
    const uint16_t down = snap->buttons_down;
    const uint16_t pressed = snap->buttons_pressed;
    const uint16_t released = snap->buttons_released;

    /* Fn + T1: Momentary THROW */
    if ((down & SP1_BTN_BIT(SP1_BTN_TRACK_1)) != 0U) {
        ui->dsp.delay_throw = true;
        ui->fn_action_used = true;
        ui->btn_consumed_mask |= SP1_BTN_BIT(SP1_BTN_TRACK_1);
    } else {
        ui->dsp.delay_throw = false;
    }

    /* Fn + T2: HOLD / FREEZE (tap = toggle Line A; long-press >= 400 ms = Hold All 4) */
    if ((pressed & SP1_BTN_BIT(SP1_BTN_TRACK_2)) != 0U) {
        ui->fn_t2_held_ms = 0U;
        ui->fn_t2_long_triggered = false;
        ui->fn_action_used = true;
        ui->btn_consumed_mask |= SP1_BTN_BIT(SP1_BTN_TRACK_2);
    }
    if ((down & SP1_BTN_BIT(SP1_BTN_TRACK_2)) != 0U) {
        ui->fn_t2_held_ms += dt_ms;
        if (!ui->fn_t2_long_triggered && ui->fn_t2_held_ms >= SP1_DUB_UI_HOLD_ALL_MS) {
            ui->dsp.delay_hold_mode = (uint8_t)SP1_DUB_HOLD_ALL;
            ui->fn_t2_long_triggered = true;
        }
    }
    if ((released & SP1_BTN_BIT(SP1_BTN_TRACK_2)) != 0U) {
        if (!ui->fn_t2_long_triggered) {
            if (ui->dsp.delay_hold_mode == (uint8_t)SP1_DUB_HOLD_OFF) {
                ui->dsp.delay_hold_mode = (uint8_t)SP1_DUB_HOLD_LINE_A;
            } else {
                ui->dsp.delay_hold_mode = (uint8_t)SP1_DUB_HOLD_OFF;
            }
        }
        ui->fn_t2_held_ms = 0U;
    }

    /* Fn + T3: Toggle REVERSE */
    if ((pressed & SP1_BTN_BIT(SP1_BTN_TRACK_3)) != 0U) {
        ui->dsp.delay_reverse = !ui->dsp.delay_reverse;
        ui->fn_action_used = true;
        ui->btn_consumed_mask |= SP1_BTN_BIT(SP1_BTN_TRACK_3);
    }

    /* Fn + T4: PURGE */
    if ((pressed & SP1_BTN_BIT(SP1_BTN_TRACK_4)) != 0U) {
        ui->dsp.delay_purge_seq++;
        ui->purge_anim_ms = SP1_DUB_UI_PURGE_ANIM_MS;
        ui->fn_action_used = true;
        ui->btn_consumed_mask |= SP1_BTN_BIT(SP1_BTN_TRACK_4);
    }

    /* Fn + RWD / FWD: Momentary +/-6% DJ Tape Tempo Bend */
    if (seq != NULL) {
        const bool rwd = (down & SP1_BTN_BIT(SP1_BTN_RWD)) != 0U;
        const bool fwd = (down & SP1_BTN_BIT(SP1_BTN_FWD)) != 0U;
        if (rwd && !fwd) {
            sp1_clock_set_tempo_bend(&seq->clock, -1);
            ui->fn_action_used = true;
            ui->btn_consumed_mask |= SP1_BTN_BIT(SP1_BTN_RWD);
        } else if (fwd && !rwd) {
            sp1_clock_set_tempo_bend(&seq->clock, +1);
            ui->fn_action_used = true;
            ui->btn_consumed_mask |= SP1_BTN_BIT(SP1_BTN_FWD);
        } else {
            sp1_clock_set_tempo_bend(&seq->clock, 0);
        }
    }

    /* Fn + F1..F4: Hold Speed, Echo Cutoff Ride, Tape Time Glide, Global Surface */
    for (uint8_t f = 0U; f < SP1_NUM_FADERS; ++f) {
        if (!fader_moved(ui, snap, f)) {
            continue;
        }
        ui->fn_action_used = true;
        const float norm = clamp01_ui(snap->fader_norm[f]);
        if (f == 0U) {
            uint32_t spd = (uint32_t)(norm * (float)SP1_DUB_SPEED_COUNT);
            if (spd >= SP1_DUB_SPEED_COUNT) {
                spd = SP1_DUB_SPEED_COUNT - 1U;
            }
            ui->dsp.delay_hold_speed = (uint8_t)spd;
            set_meter_discrete(ui, (uint8_t)spd, SP1_DUB_SPEED_COUNT, SP1_DUB_UI_PARAM_METER_FADER_MS);
        } else if (f == 1U) {
            ui->dsp.delay_cutoff = norm;
            set_meter_unbalanced(ui, norm, SP1_DUB_UI_PARAM_METER_FADER_MS);
        } else if (f == 2U) {
            ui->dsp.delay_time = norm;
            ui->dsp.delay_free_dragging = true;
            ui->delay_drag_ms = SP1_DUB_UI_DELAY_SETTLE_MS;
            set_meter_unbalanced(ui, norm, SP1_DUB_UI_PARAM_METER_FADER_MS);
        } else {
            ui->dsp.surface_level = norm;
            set_meter_unbalanced(ui, norm, SP1_DUB_UI_PARAM_METER_FADER_MS);
        }
    }
}

void sp1_dub_ui_update_ex(sp1_dub_ui_mapper_t *ui,
                          sp1_dub_seq_t *seq,
                          const sp1_controls_snapshot_t *snap,
                          uint32_t dt_ms) {
    if (ui == NULL || snap == NULL) {
        return;
    }

    if (!ui->initialized) {
        latch_faders(ui, snap);
        ui->initialized = true;
    }

    /* Advance timers */
    ui->anim_phase_ms += dt_ms;
    if (ui->volume_hud_ms > dt_ms) { ui->volume_hud_ms -= dt_ms; } else { ui->volume_hud_ms = 0U; }
    if (ui->mode_toast_ms > dt_ms) { ui->mode_toast_ms -= dt_ms; } else { ui->mode_toast_ms = 0U; }
    if (ui->battery_toast_ms > dt_ms) { ui->battery_toast_ms -= dt_ms; } else { ui->battery_toast_ms = 0U; }
    if (ui->meter_ms > dt_ms) { ui->meter_ms -= dt_ms; } else { ui->meter_ms = 0U; ui->meter_style = SP1_DUB_METER_NONE; }
    if (ui->purge_anim_ms > dt_ms) { ui->purge_anim_ms -= dt_ms; } else { ui->purge_anim_ms = 0U; }

    if (ui->delay_drag_ms > dt_ms) {
        ui->delay_drag_ms -= dt_ms;
    } else if (ui->delay_drag_ms > 0U) {
        ui->delay_drag_ms = 0U;
        ui->dsp.delay_free_dragging = false;
    }

    /* Decay track hit flashes (~140 ms full decay) */
    const uint32_t flash_decay = (dt_ms * 2U);
    for (uint8_t t = 0U; t < SP1_DUB_NUM_TRACKS; ++t) {
        if (ui->track_flash[t] > flash_decay) {
            ui->track_flash[t] = (uint8_t)(ui->track_flash[t] - flash_decay);
        } else {
            ui->track_flash[t] = 0U;
        }
    }

    const uint16_t down = snap->buttons_down;
    const uint16_t pressed = snap->buttons_pressed;
    const uint16_t released = snap->buttons_released;

    /* 1. Standalone Vol- / Vol+ (100% standalone, zero chords) */
    if ((pressed & SP1_BTN_BIT(SP1_BTN_VOL_DOWN)) != 0U) {
        if (ui->dsp.master_volume > SP1_DUB_UI_VOLUME_STEP) {
            ui->dsp.master_volume = (uint8_t)(ui->dsp.master_volume - SP1_DUB_UI_VOLUME_STEP);
        } else {
            ui->dsp.master_volume = SP1_DUB_UI_VOLUME_MIN;
        }
        ui->volume_hud_ms = SP1_DUB_UI_VOLUME_HUD_MS;
    }
    if ((pressed & SP1_BTN_BIT(SP1_BTN_VOL_UP)) != 0U) {
        const uint16_t nv = (uint16_t)ui->dsp.master_volume + SP1_DUB_UI_VOLUME_STEP;
        ui->dsp.master_volume = (nv > SP1_DUB_UI_VOLUME_MAX) ? SP1_DUB_UI_VOLUME_MAX : (uint8_t)nv;
        ui->volume_hud_ms = SP1_DUB_UI_VOLUME_HUD_MS;
    }

    /* 2. Standalone Play button (AIN0 dominates T1..T4; NEVER in chords) */
    if ((pressed & SP1_BTN_BIT(SP1_BTN_PLAY)) != 0U && seq != NULL) {
        if (sp1_dub_seq_is_running(seq)) {
            sp1_dub_seq_stop(seq);
        } else {
            sp1_dub_seq_start(seq);
        }
    }

    const bool playing = (seq != NULL) ? sp1_dub_seq_is_running(seq) : false;

    /* 3. Function (P0.27): Short press cycles modes; Hold while playing = Dub Moves;
     *    Hold >= 3 s while stopped = SYSTEM_OFF */
    const bool fn_down = (down & SP1_BTN_BIT(SP1_BTN_FN)) != 0U;
    if ((pressed & SP1_BTN_BIT(SP1_BTN_FN)) != 0U) {
        ui->fn_held_ms = 0U;
        ui->fn_action_used = false;
        ui->fn_moves_active = false;
        ui->poweroff_requested = false;
    }

    if (fn_down) {
        ui->fn_held_ms += dt_ms;
        if (playing) {
            const bool chord_hit = ((down & (SP1_BTN_TRACK_MASK | SP1_BTN_BIT(SP1_BTN_RWD) | SP1_BTN_BIT(SP1_BTN_FWD))) != 0U);
            if (!ui->fn_moves_active && (ui->fn_held_ms >= SP1_DUB_UI_FN_HOLD_MS || chord_hit)) {
                ui->fn_moves_active = true;
                latch_faders(ui, snap);
            }
            if (ui->fn_moves_active) {
                handle_dub_moves_overlay(ui, seq, snap, dt_ms);
            }
        } else {
            if (ui->fn_moves_active) {
                ui->fn_moves_active = false;
                ui->dsp.delay_throw = false;
                if (seq != NULL) {
                    sp1_clock_set_tempo_bend(&seq->clock, 0);
                }
                latch_faders(ui, snap);
            }
            if (!ui->fn_action_used && ui->fn_held_ms >= SP1_DUB_UI_FN_POWEROFF_MS) {
                ui->poweroff_requested = true;
            }
        }
    }

    if ((released & SP1_BTN_BIT(SP1_BTN_FN)) != 0U) {
        const bool was_short_tap = (!ui->fn_action_used && ui->fn_held_ms < SP1_DUB_UI_FN_HOLD_MS);
        ui->dsp.delay_throw = false;
        if (seq != NULL) {
            sp1_clock_set_tempo_bend(&seq->clock, 0);
        }
        if (ui->fn_moves_active) {
            ui->fn_moves_active = false;
            latch_faders(ui, snap);
        }
        ui->btn_consumed_mask &= down;
        ui->fn_held_ms = 0U;
        ui->fn_action_used = false;

        if (was_short_tap) {
            const uint8_t next_mode = (uint8_t)(((uint32_t)ui->mode + 1U) % SP1_DUB_UI_MODE_COUNT);
            sp1_dub_ui_set_mode(ui, snap, (sp1_dub_ui_mode_t)next_mode);
        }
    }

    if (ui->fn_moves_active || fn_down) {
        ui->btn_consumed_mask &= (uint16_t)~released;
        ui->prev_fn_moves_active = ui->fn_moves_active;
        return;
    }
    ui->prev_fn_moves_active = false;

    /* 4. Track hold detection (Hold T_x + F1..F4 re-latches faders) */
    const int8_t held_track = find_held_track(down);
    if (held_track != ui->prev_held_track) {
        latch_faders(ui, snap);
        ui->prev_held_track = held_track;
    }

    /* 5. Mode-specific Faders (Unshifted vs Hold T_x + F1..F4) */
    for (uint8_t f = 0U; f < SP1_NUM_FADERS; ++f) {
        if (!fader_moved(ui, snap, f)) {
            continue;
        }
        const float norm = clamp01_ui(snap->fader_norm[f]);

        if (held_track >= 0) {
            const uint8_t ht = (uint8_t)held_track;
            ui->focused_track = ht;
            ui->btn_consumed_mask |= SP1_BTN_BIT(SP1_BTN_TRACK_1 + ht);

            switch (ui->mode) {
                case SP1_DUB_UI_MODE_DUB:
                    if (f == 0U) {
                        ui->dsp.delay_time = norm;
                        ui->dsp.delay_free_dragging = true;
                        ui->delay_drag_ms = SP1_DUB_UI_DELAY_SETTLE_MS;
                        set_meter_unbalanced(ui, norm, SP1_DUB_UI_PARAM_METER_FADER_MS);
                    } else if (f == 1U) {
                        uint32_t rp = (uint32_t)(norm * (float)SP1_DUB_RATIO_COUNT);
                        if (rp >= SP1_DUB_RATIO_COUNT) { rp = SP1_DUB_RATIO_COUNT - 1U; }
                        ui->dsp.delay_ratio_preset = (uint8_t)rp;
                        set_meter_discrete(ui, (uint8_t)rp, SP1_DUB_RATIO_COUNT, SP1_DUB_UI_PARAM_METER_FADER_MS);
                    } else if (f == 2U) {
                        ui->dsp.surface_level = norm;
                        set_meter_unbalanced(ui, norm, SP1_DUB_UI_PARAM_METER_FADER_MS);
                    } else {
                        ui->dsp.delay_wow = norm;
                        set_meter_unbalanced(ui, norm, SP1_DUB_UI_PARAM_METER_FADER_MS);
                    }
                    break;

                case SP1_DUB_UI_MODE_CHORD:
                    if (f == 0U) {
                        uint32_t eng = (uint32_t)(norm * (float)SP1_DUB_ENGINE_COUNT);
                        if (eng >= SP1_DUB_ENGINE_COUNT) { eng = SP1_DUB_ENGINE_COUNT - 1U; }
                        ui->dsp.chord_engine = (uint8_t)eng;
                        ui->dsp.voice_params[SP1_DUB_TRACK_CHORD][3] = norm;
                        set_meter_discrete(ui, (uint8_t)eng, SP1_DUB_ENGINE_COUNT, SP1_DUB_UI_PARAM_METER_FADER_MS);
                    } else if (f == 1U) {
                        ui->dsp.voice_params[SP1_DUB_TRACK_CHORD][2] = norm;
                        set_meter_unbalanced(ui, norm, SP1_DUB_UI_PARAM_METER_FADER_MS);
                    } else if (f == 2U && seq != NULL) {
                        sp1_dub_seq_set_sub_octave(seq, (norm >= 0.5f) ? 1U : 0U);
                        uint32_t gr = (uint32_t)(norm * (float)SP1_DUB_GROOVE_COUNT);
                        if (gr >= SP1_DUB_GROOVE_COUNT) { gr = SP1_DUB_GROOVE_COUNT - 1U; }
                        sp1_dub_seq_set_chord_groove(seq, (sp1_dub_chord_groove_t)gr);
                        set_meter_discrete(ui, (uint8_t)gr, SP1_DUB_GROOVE_COUNT, SP1_DUB_UI_PARAM_METER_FADER_MS);
                    } else if (f == 3U && seq != NULL) {
                        sp1_dub_seq_set_sub_density(seq, norm);
                        sp1_dub_seq_set_sub_slide(seq, norm * 0.75f);
                        set_meter_unbalanced(ui, norm, SP1_DUB_UI_PARAM_METER_FADER_MS);
                    }
                    break;

                case SP1_DUB_UI_MODE_GROOVE:
                    if (seq != NULL) {
                        if (f == 0U) {
                            uint32_t spd = (uint32_t)(norm * 5.0f);
                            if (spd > 4U) { spd = 4U; }
                            sp1_dub_seq_set_track_speed(seq, ht, (uint8_t)spd);
                            set_meter_discrete(ui, (uint8_t)spd, 5U, SP1_DUB_UI_PARAM_METER_FADER_MS);
                        } else if (f == 1U) {
                            const uint8_t n_steps = seq->tracks[ht].euclid.steps;
                            uint8_t rot = (uint8_t)(norm * (float)(n_steps - 1U) + 0.5f);
                            sp1_dub_seq_set_track_rotation(seq, ht, rot);
                            set_meter_base2(ui, rot, SP1_DUB_UI_PARAM_METER_FADER_MS);
                        } else if (f == 2U) {
                            float bip = (norm * 2.0f) - 1.0f;
                            if (norm >= 0.42f && norm <= 0.58f) { bip = 0.0f; }
                            sp1_dub_seq_set_track_nudge_ms(seq, ht, bip * SP1_DUB_SEQ_NUDGE_MAX_MS);
                            set_meter_bipolar(ui, bip, SP1_DUB_UI_PARAM_METER_FADER_MS);
                        } else {
                            uint8_t len = (uint8_t)(1.0f + (norm * 31.0f) + 0.5f);
                            sp1_dub_seq_set_track_steps(seq, ht, len);
                            set_meter_base2(ui, len, SP1_DUB_UI_PARAM_METER_FADER_MS);
                        }
                    }
                    break;

                case SP1_DUB_UI_MODE_MIXER:
                    if (f == 0U) {
                        ui->dsp.track_tone[ht] = norm;
                        set_meter_bipolar(ui, (norm * 2.0f) - 1.0f, SP1_DUB_UI_PARAM_METER_FADER_MS);
                    } else if (f == 1U) {
                        ui->dsp.track_pan[ht] = norm;
                        set_meter_bipolar(ui, (norm * 2.0f) - 1.0f, SP1_DUB_UI_PARAM_METER_FADER_MS);
                    } else if (f == 2U) {
                        ui->dsp.track_delay_send[ht] = norm;
                        set_meter_unbalanced(ui, norm, SP1_DUB_UI_PARAM_METER_FADER_MS);
                    } else if (seq != NULL) {
                        sp1_dub_seq_set_track_prob(seq, ht, norm);
                        set_meter_unbalanced(ui, norm, SP1_DUB_UI_PARAM_METER_FADER_MS);
                    }
                    break;

                case SP1_DUB_UI_MODE_VOICE:
                default:
                    ui->dsp.voice_params[ht][f] = norm;
                    if (ht == SP1_DUB_TRACK_CHORD && f == 3U) {
                        uint32_t eng = (uint32_t)(norm * (float)SP1_DUB_ENGINE_COUNT);
                        if (eng >= SP1_DUB_ENGINE_COUNT) { eng = SP1_DUB_ENGINE_COUNT - 1U; }
                        ui->dsp.chord_engine = (uint8_t)eng;
                    }
                    set_meter_unbalanced(ui, norm, SP1_DUB_UI_PARAM_METER_FADER_MS);
                    break;
            }
        } else {
            /* Unshifted F1..F4 per mode */
            switch (ui->mode) {
                case SP1_DUB_UI_MODE_DUB:
                    if (f == 0U) { ui->dsp.delay_feedback = norm * 0.92f; }
                    else if (f == 1U) { ui->dsp.delay_cutoff = norm; }
                    else if (f == 2U) { ui->dsp.delay_drive_res = norm; }
                    else { ui->dsp.delay_wet = norm; }
                    set_meter_unbalanced(ui, norm, SP1_DUB_UI_PARAM_METER_FADER_MS);
                    break;

                case SP1_DUB_UI_MODE_CHORD:
                    if (f == 0U) {
                        ui->dsp.voice_params[SP1_DUB_TRACK_CHORD][0] = norm;
                        set_meter_unbalanced(ui, norm, SP1_DUB_UI_PARAM_METER_FADER_MS);
                    } else if (f == 1U) {
                        ui->dsp.voice_params[SP1_DUB_TRACK_CHORD][1] = norm;
                        set_meter_unbalanced(ui, norm, SP1_DUB_UI_PARAM_METER_FADER_MS);
                    } else if (f == 2U) {
                        uint8_t pc = (uint8_t)(norm * 11.0f + 0.5f);
                        if (pc > 11U) { pc = 11U; }
                        if (seq != NULL) {
                            sp1_dub_seq_set_chord_root(seq, (uint8_t)(48U + pc));
                        }
                        set_meter_base2(ui, pc, SP1_DUB_UI_PARAM_METER_FADER_MS);
                    } else {
                        uint32_t v = (uint32_t)(norm * (float)SP1_DUB_VOICING_COUNT);
                        if (v >= SP1_DUB_VOICING_COUNT) { v = SP1_DUB_VOICING_COUNT - 1U; }
                        ui->dsp.chord_voicing = (uint8_t)v;
                        set_meter_discrete(ui, (uint8_t)v, SP1_DUB_VOICING_COUNT, SP1_DUB_UI_PARAM_METER_FADER_MS);
                    }
                    break;

                case SP1_DUB_UI_MODE_GROOVE:
                    if (seq != NULL) {
                        const uint8_t n_steps = seq->tracks[f].euclid.steps;
                        uint8_t k = (uint8_t)((norm * (float)n_steps) + 0.5f);
                        sp1_dub_seq_set_track_pulses(seq, f, k);
                        ui->focused_track = f;
                        set_meter_base2(ui, k, SP1_DUB_UI_PARAM_METER_FADER_MS);
                    }
                    break;

                case SP1_DUB_UI_MODE_MIXER:
                    ui->dsp.track_level[f] = norm;
                    ui->focused_track = f;
                    set_meter_unbalanced(ui, norm, SP1_DUB_UI_PARAM_METER_FADER_MS);
                    break;

                case SP1_DUB_UI_MODE_VOICE:
                default:
                    if (f == 0U) {
                        ui->dsp.voice_params[SP1_DUB_TRACK_KICK][2] = norm;
                        set_meter_unbalanced(ui, norm, SP1_DUB_UI_PARAM_METER_FADER_MS);
                    } else if (f == 1U) {
                        uint32_t eng = (uint32_t)(norm * (float)SP1_DUB_ENGINE_COUNT);
                        if (eng >= SP1_DUB_ENGINE_COUNT) { eng = SP1_DUB_ENGINE_COUNT - 1U; }
                        ui->dsp.chord_engine = (uint8_t)eng;
                        ui->dsp.voice_params[SP1_DUB_TRACK_CHORD][3] = norm;
                        set_meter_discrete(ui, (uint8_t)eng, SP1_DUB_ENGINE_COUNT, SP1_DUB_UI_PARAM_METER_FADER_MS);
                    } else if (f == 2U) {
                        ui->dsp.voice_params[SP1_DUB_TRACK_SUB][0] = norm;
                        set_meter_unbalanced(ui, norm, SP1_DUB_UI_PARAM_METER_FADER_MS);
                    } else {
                        ui->dsp.voice_params[SP1_DUB_TRACK_PERC][1] = norm;
                        set_meter_unbalanced(ui, norm, SP1_DUB_UI_PARAM_METER_FADER_MS);
                    }
                    break;
            }
        }
    }

    /* 6. Mode-specific Track Taps (T1..T4 release if not consumed by Hold+Fader) */
    for (uint8_t t = 0U; t < SP1_DUB_NUM_TRACKS; ++t) {
        const uint16_t bit = SP1_BTN_BIT(SP1_BTN_TRACK_1 + t);
        if ((released & bit) != 0U) {
            if ((ui->btn_consumed_mask & bit) != 0U) {
                ui->btn_consumed_mask &= (uint16_t)~bit;
                continue;
            }
            if (ui->mode == SP1_DUB_UI_MODE_CHORD) {
                if (t == 0U && seq != NULL) {
                    sp1_dub_seq_trigger_manual(seq, SP1_DUB_TRACK_CHORD, seq->chord_root_midi, 118U, true);
                    ui->track_flash[1] = 255U;
                } else if (t == 1U && seq != NULL) {
                    sp1_dub_seq_mutate_sub(seq);
                    ui->track_flash[2] = 220U;
                } else if (t == 2U && seq != NULL) {
                    sp1_dub_seq_regen_sub(seq);
                    ui->track_flash[2] = 255U;
                } else if (t == 3U) {
                    ui->dsp.chord_inversion = (uint8_t)((ui->dsp.chord_inversion + 1U) & 3U);
                    set_meter_discrete(ui, ui->dsp.chord_inversion, 4U, SP1_DUB_UI_PARAM_METER_ROCKER_MS);
                }
            } else if (ui->mode == SP1_DUB_UI_MODE_VOICE) {
                if (seq != NULL) {
                    uint8_t note = (t == SP1_DUB_TRACK_SUB) ? 36U : seq->chord_root_midi;
                    sp1_dub_seq_trigger_manual(seq, t, note, 118U, true);
                }
                ui->track_flash[t] = 255U;
            } else if (seq != NULL) {
                /* Modes 1 (DUB), 3 (GROOVE), 4 (MIXER): Mute Toggle */
                sp1_dub_seq_toggle_track_mute(seq, t);
            }
        }
    }

    /* 7. Mode-specific RWD (<<) / FWD (>>) Rocker */
    const bool rwd_press = (pressed & SP1_BTN_BIT(SP1_BTN_RWD)) != 0U;
    const bool fwd_press = (pressed & SP1_BTN_BIT(SP1_BTN_FWD)) != 0U;
    const bool rwd_down = (down & SP1_BTN_BIT(SP1_BTN_RWD)) != 0U;
    const bool fwd_down = (down & SP1_BTN_BIT(SP1_BTN_FWD)) != 0U;

    if (rwd_press || fwd_press) {
        ui->rocker_hold_ms = 0U;
        ui->rocker_repeat_ms = 0U;
        const int8_t dir = fwd_press ? +1 : -1;

        switch (ui->mode) {
            case SP1_DUB_UI_MODE_DUB: {
                int32_t nr = (int32_t)ui->dsp.delay_route + (int32_t)dir;
                if (nr < 0) { nr = (int32_t)SP1_DUB_ROUTE_COUNT - 1; }
                if (nr >= (int32_t)SP1_DUB_ROUTE_COUNT) { nr = 0; }
                ui->dsp.delay_route = (uint8_t)nr;
                set_meter_discrete(ui, ui->dsp.delay_route, SP1_DUB_ROUTE_COUNT, SP1_DUB_UI_PARAM_METER_ROCKER_MS);
                break;
            }
            case SP1_DUB_UI_MODE_CHORD:
                if (seq != NULL) {
                    sp1_dub_seq_transpose_root(seq, dir);
                    set_meter_base2(ui, (uint32_t)(seq->chord_root_midi - 36U), SP1_DUB_UI_PARAM_METER_ROCKER_MS);
                }
                break;
            case SP1_DUB_UI_MODE_GROOVE:
                if (seq != NULL) {
                    sp1_dub_seq_set_swing(seq, seq->swing + ((float)dir * 0.02f));
                    const float norm_sw = (seq->swing - SP1_DUB_SEQ_SWING_MIN) * 6.25f; /* / 0.16f */
                    set_meter_unbalanced(ui, norm_sw, SP1_DUB_UI_PARAM_METER_ROCKER_MS);
                }
                break;
            case SP1_DUB_UI_MODE_MIXER:
                if (seq != NULL) {
                    int32_t bpm = (int32_t)sp1_dub_seq_get_bpm_x100(seq) +
                                  ((int32_t)dir * (int32_t)SP1_DUB_UI_BPM_FINE_STEP_X100);
                    if (bpm < (int32_t)SP1_DUB_UI_BPM_MIN_X100) { bpm = (int32_t)SP1_DUB_UI_BPM_MIN_X100; }
                    if (bpm > (int32_t)SP1_DUB_UI_BPM_MAX_X100) { bpm = (int32_t)SP1_DUB_UI_BPM_MAX_X100; }
                    sp1_dub_seq_set_bpm_x100(seq, (uint32_t)bpm);
                    const float norm_b = (float)(bpm - (int32_t)SP1_DUB_UI_BPM_MIN_X100) * 0.0000833333f;
                    set_meter_unbalanced(ui, norm_b, SP1_DUB_UI_PARAM_METER_ROCKER_MS);
                }
                break;
            case SP1_DUB_UI_MODE_VOICE:
            default: {
                int32_t nk = (int32_t)ui->dsp.active_kit + (int32_t)dir;
                if (nk < 0) { nk = (int32_t)SP1_DUB_NUM_KITS - 1; }
                if (nk >= (int32_t)SP1_DUB_NUM_KITS) { nk = 0; }
                apply_kit_to_ui(ui, seq, (uint8_t)nk);
                set_meter_discrete(ui, ui->dsp.active_kit, SP1_DUB_NUM_KITS, SP1_DUB_UI_PARAM_METER_ROCKER_MS);
                break;
            }
        }
    } else if (ui->mode == SP1_DUB_UI_MODE_MIXER && (rwd_down ^ fwd_down) && seq != NULL) {
        /* Mode 4 Mixer: Hold RWD/FWD auto-repeats +/-5 BPM */
        ui->rocker_hold_ms += dt_ms;
        if (ui->rocker_hold_ms >= SP1_DUB_UI_ROCKER_HOLD_DELAY_MS) {
            ui->rocker_repeat_ms += dt_ms;
            if (ui->rocker_repeat_ms >= SP1_DUB_UI_ROCKER_REPEAT_MS) {
                ui->rocker_repeat_ms = 0U;
                const int32_t dir = fwd_down ? +1 : -1;
                int32_t bpm = (int32_t)sp1_dub_seq_get_bpm_x100(seq) +
                              (dir * (int32_t)SP1_DUB_UI_BPM_HOLD_STEP_X100);
                if (bpm < (int32_t)SP1_DUB_UI_BPM_MIN_X100) { bpm = (int32_t)SP1_DUB_UI_BPM_MIN_X100; }
                if (bpm > (int32_t)SP1_DUB_UI_BPM_MAX_X100) { bpm = (int32_t)SP1_DUB_UI_BPM_MAX_X100; }
                sp1_dub_seq_set_bpm_x100(seq, (uint32_t)bpm);
                const float norm_b = (float)(bpm - (int32_t)SP1_DUB_UI_BPM_MIN_X100) * 0.0000833333f;
                set_meter_unbalanced(ui, norm_b, SP1_DUB_UI_PARAM_METER_ROCKER_MS);
            }
        }
    }
}

/* ── Dual 4-LED Priority Renderer ("The Screenless Record") ──────────────── */

static void render_unbalanced_4(float norm, uint8_t out[4]) {
    const float scaled = clamp01_ui(norm) * 4.0f;
    for (uint8_t i = 0U; i < 4U; ++i) {
        const float rem = scaled - (float)i;
        if (rem >= 1.0f) { out[i] = 255U; }
        else if (rem <= 0.0f) { out[i] = 0U; }
        else { out[i] = clamp_u8((int32_t)(rem * 255.0f)); }
    }
}

static void render_bipolar_4(float bip, uint8_t out[4]) {
    memset(out, 0, 4U);
    if (bip > -0.08f && bip < 0.08f) {
        out[1] = 160U;
        out[2] = 160U;
        return;
    }
    if (bip < 0.0f) {
        const float mag = -bip;
        out[1] = 200U;
        out[0] = clamp_u8((int32_t)(mag * 255.0f));
    } else {
        out[2] = 200U;
        out[3] = clamp_u8((int32_t)(bip * 255.0f));
    }
}

static void render_base2_4(uint32_t val, uint8_t out[4]) {
    const uint32_t m = val & 0x0FU;
    out[0] = ((m & 8U) != 0U) ? 255U : 0U;
    out[1] = ((m & 4U) != 0U) ? 255U : 0U;
    out[2] = ((m & 2U) != 0U) ? 255U : 0U;
    out[3] = ((m & 1U) != 0U) ? 255U : 0U;
}

static void render_discrete_4(uint8_t slot, uint8_t total, uint8_t out[4]) {
    memset(out, 0, 4U);
    if (total <= 4U) {
        if (slot < 4U) { out[slot] = 255U; }
    } else if (slot < 4U) {
        out[slot] = 255U;
    } else {
        /* Slots 4, 5: light outer pairs for clear 5-6 slot distinction */
        out[slot - 4U] = 255U;
        out[3] = 255U;
    }
}

static void render_mode_indicator(sp1_dub_ui_mode_t mode, uint8_t brightness, uint8_t out[4]) {
    memset(out, 0, 4U);
    if (mode == SP1_DUB_UI_MODE_VOICE) {
        out[0] = brightness;
        out[3] = brightness;
    } else if ((uint32_t)mode < 4U) {
        out[(uint32_t)mode] = brightness;
    }
}

void sp1_dub_ui_render_leds(const sp1_dub_ui_mapper_t *ui,
                            const sp1_dub_seq_t *seq,
                            sp1_led_frame_t *out_frame) {
    if (ui == NULL || out_frame == NULL) {
        return;
    }
    memset(out_frame, 0, sizeof(*out_frame));

    /* ── 1. Track LEDs (PWM2) ── */
    if (ui->meter_ms > 0U && ui->meter_style != SP1_DUB_METER_NONE) {
        /* Priority 1: Temporary parameter meter */
        switch (ui->meter_style) {
            case SP1_DUB_METER_UNBALANCED:
                render_unbalanced_4(ui->meter_norm, out_frame->track);
                break;
            case SP1_DUB_METER_MIDDLE_BALANCED:
                render_bipolar_4(ui->meter_bipolar, out_frame->track);
                break;
            case SP1_DUB_METER_BASE2:
                render_base2_4(ui->meter_int, out_frame->track);
                break;
            case SP1_DUB_METER_DISCRETE:
                render_discrete_4(ui->meter_slot, ui->meter_num_slots, out_frame->track);
                break;
            default:
                break;
        }
    } else if (ui->purge_anim_ms > 0U) {
        /* Priority 2a: PURGE fast collapse */
        const uint8_t lvl = clamp_u8((int32_t)((ui->purge_anim_ms * 255U) >> 8U));
        for (uint8_t i = 0U; i < 4U; ++i) {
            out_frame->track[i] = lvl;
        }
    } else if (ui->dsp.delay_throw) {
        /* Priority 2b: THROW white-hot flash */
        for (uint8_t i = 0U; i < 4U; ++i) {
            out_frame->track[i] = 255U;
        }
    } else if (ui->dsp.delay_reverse) {
        /* Priority 2c: REVERSE backward chase (3 -> 2 -> 1 -> 0) */
        const uint8_t step = (uint8_t)(3U - ((ui->anim_phase_ms >> 7U) & 3U));
        for (uint8_t i = 0U; i < 4U; ++i) {
            out_frame->track[i] = (i == step) ? 255U : 28U;
        }
    } else if (ui->dsp.delay_hold_mode != (uint8_t)SP1_DUB_HOLD_OFF) {
        /* Priority 2d: HOLD breathing glow on frozen line A (or all 4 lines) */
        const uint32_t tri = (ui->anim_phase_ms >> 2U) & 0xFFU;
        const uint32_t breath = (tri < 128U) ? (80U + tri) : (80U + (255U - tri));
        const uint8_t b = clamp_u8((int32_t)breath);
        if (ui->dsp.delay_hold_mode == (uint8_t)SP1_DUB_HOLD_LINE_A) {
            out_frame->track[0] = b;
            for (uint8_t i = 1U; i < 4U; ++i) {
                out_frame->track[i] = clamp_u8((int32_t)(ui->echo_energy[i] * 255.0f));
            }
        } else {
            for (uint8_t i = 0U; i < 4U; ++i) {
                out_frame->track[i] = b;
            }
        }
    } else if (ui->mode == SP1_DUB_UI_MODE_DUB) {
        /* Priority 3 (Mode 1 DUB Home): Live Echo Energy Meters across Lines A-D */
        for (uint8_t i = 0U; i < SP1_DUB_DELAY_LINES; ++i) {
            int32_t bri = (int32_t)(ui->echo_energy[i] * 255.0f);
            if (bri < 12 && seq != NULL && !seq->tracks[i].muted) {
                bri = 12; /* Subtle dim groove baseline */
            }
            out_frame->track[i] = clamp_u8(bri);
        }
    } else {
        /* Priority 4 (Modes 2-5): Per-track trigger flashes + mute state */
        for (uint8_t t = 0U; t < SP1_DUB_NUM_TRACKS; ++t) {
            const bool muted = (seq != NULL) ? seq->tracks[t].muted : false;
            const uint8_t idle = muted ? 8U : 32U;
            out_frame->track[t] = (ui->track_flash[t] > idle) ? ui->track_flash[t] : idle;
        }
    }

    /* ── 2. Side LEDs (PWM3) ── */
    const bool playing = (seq != NULL) ? sp1_dub_seq_is_running(seq) : false;

    if (ui->volume_hud_ms > 0U) {
        /* Priority 1: 800 ms vertical Master Volume HUD */
        render_unbalanced_4((float)ui->dsp.master_volume * SP1_DSP_INV_127, out_frame->play);
    } else if (ui->mode_toast_ms > 0U) {
        /* Priority 2: 1.2 s solid + 2x blink Mode Toast */
        const uint32_t elapsed = SP1_DUB_UI_MODE_TOAST_TOTAL_MS - ui->mode_toast_ms;
        bool on = true;
        if (elapsed >= SP1_DUB_UI_MODE_TOAST_SOLID_MS) {
            const uint32_t blink_t = elapsed - SP1_DUB_UI_MODE_TOAST_SOLID_MS;
            const uint32_t phase = (blink_t >= (SP1_DUB_UI_MODE_TOAST_BLINK_MS * 3U)) ? 3U
                                 : (blink_t >= (SP1_DUB_UI_MODE_TOAST_BLINK_MS * 2U)) ? 2U
                                 : (blink_t >= SP1_DUB_UI_MODE_TOAST_BLINK_MS) ? 1U : 0U;
            on = ((phase & 1U) == 1U);
        }
        render_mode_indicator(ui->mode, on ? 255U : 0U, out_frame->play);
    } else if (playing && seq != NULL) {
        /* Priority 3: Quarter-note Beat Chaser overlaid on dim active-mode glow */
        render_mode_indicator(ui->mode, 48U, out_frame->play);
        const uint32_t beat = seq->last_beat_step & 3U;
        out_frame->play[beat] = 220U;
    } else if (ui->battery_toast_ms > 0U) {
        /* Priority 4: 3.0 s Battery Bar while stopped */
        render_unbalanced_4(ui->battery_level, out_frame->play);
    } else {
        /* Priority 5: Dim Active-Mode Glow */
        render_mode_indicator(ui->mode, 48U, out_frame->play);
    }
}
