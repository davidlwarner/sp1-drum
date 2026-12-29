#ifndef SP1_CORE_HIPHOP_UI_MAPPER_H
#define SP1_CORE_HIPHOP_UI_MAPPER_H

/**
 * @file hiphop_ui_mapper.h
 * @brief Pure C11 5-Mode SP-303/404 Gesture Mapper, SP-404 Live MFX Overlay,
 *        and Dual 4-LED HUD Renderer for takt-hiphop.
 *
 * Hardware-safe contract:
 *  - Play (AIN0) is standalone Start/Stop and NEVER accepted in chords.
 *  - Vol- / Vol+ are 100% standalone Master Volume (+/-8, 800 ms Side LED HUD).
 *  - Fn short-press (< 200 ms) cycles Modes 1 -> 2 -> 3 -> 4 -> 5 -> 1.
 *  - Fn hold while playing (>= 200 ms or chorded) opens SP-404 Live MFX Overlay:
 *      Fn+T1 Vinyl Brake, Fn+T2 DJFX Looper, Fn+T3 Drum Drop, Fn+T4 Echo Throw,
 *      Fn+F1 Brake Speed/DJFX Pitch, Fn+F2 Isolator, Fn+F3 Grit, Fn+F4 Pump/Crackle,
 *      Fn+RWD/FWD +/-6% Turntable Nudge.
 *  - Anti-clobber fader latch requires delta >= 64 (~1.6% of 4080 SAADC range).
 *  - Zero Zephyr headers, zero dynamic allocation, C11 / C++17 compatible.
 */

#include <stdbool.h>
#include <stdint.h>

#include "core/hiphop_seq.h"
#include "dsp/hiphop_fx.h"
#include "dsp/hiphop_voices.h"
#include "hal/hal_controls.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SP1_HH_UI_BPM_MIN_X100          6000U
#define SP1_HH_UI_BPM_MAX_X100          14000U
#define SP1_HH_UI_BPM_FINE_STEP_X100    200U
#define SP1_HH_UI_BPM_HOLD_STEP_X100    500U
#define SP1_HH_UI_ROCKER_HOLD_DELAY_MS  350U
#define SP1_HH_UI_ROCKER_REPEAT_MS      200U

#define SP1_HH_UI_VOLUME_MIN            0U
#define SP1_HH_UI_VOLUME_MAX            127U
#define SP1_HH_UI_VOLUME_DEFAULT        64U
#define SP1_HH_UI_VOLUME_STEP           8U

#define SP1_HH_UI_FADER_ENGAGE_DELTA    64

#define SP1_HH_UI_FN_HOLD_MS            200U
#define SP1_HH_UI_VOLUME_HUD_MS         800U
#define SP1_HH_UI_MODE_TOAST_SOLID_MS   1200U
#define SP1_HH_UI_MODE_TOAST_BLINK_MS   120U
#define SP1_HH_UI_MODE_TOAST_TOTAL_MS   (SP1_HH_UI_MODE_TOAST_SOLID_MS + (4U * SP1_HH_UI_MODE_TOAST_BLINK_MS))
#define SP1_HH_UI_BATTERY_TOAST_MS      3000U
#define SP1_HH_UI_PARAM_METER_FADER_MS  600U
#define SP1_HH_UI_PARAM_METER_ROCKER_MS 900U

typedef enum {
    SP1_HH_UI_MODE_VINYL  = 0, /* Side LED 1: Vinyl Sim Comp, Isolator, 12-Bit Grit, Echo Wet */
    SP1_HH_UI_MODE_CHORD  = 1, /* Side LED 2: Cutoff, Decay, Key, Progression, MPC Chop Pads T1-T4 */
    SP1_HH_UI_MODE_GROOVE = 2, /* Side LED 3: Groove/Euclid Density, Swing, Dilla Drag, Ghosts */
    SP1_HH_UI_MODE_MIXER  = 3, /* Side LED 4: Track Levels, Tone, Pan, Echo Send, Pump, BPM */
    SP1_HH_UI_MODE_KIT    = 4, /* Side LEDs 1+4: Voice Macros, Pad Audition, 4 Kits, Deep Edit */
    SP1_HH_UI_MODE_COUNT  = 5
} sp1_hh_ui_mode_t;

typedef enum {
    SP1_HH_METER_NONE            = 0,
    SP1_HH_METER_UNBALANCED      = 1,
    SP1_HH_METER_MIDDLE_BALANCED = 2,
    SP1_HH_METER_DISCRETE        = 3
} sp1_hh_meter_style_t;

typedef struct {
    /* SP-303/404 Master FX */
    float vinyl_comp;
    float isolator;
    float grit;
    float echo_wet;
    float wow_flutter;
    float crackle_level;
    float echo_feedback;
    float brake_speed;
    uint8_t echo_div;           /* sp1_hh_echo_div_t [0..4] */
    uint8_t djfx_div;           /* sp1_hh_djfx_div_t (fixed 1/16 in SP-1 UI; API configurable) */
    float djfx_pitch;           /* [0.50f..1.0f] */
    bool brake_active;
    bool djfx_active;
    bool drum_drop_active;
    bool echo_throw_active;

    /* Chord & Voice Parameters */
    float voice_params[SP1_HH_NUM_TRACKS][SP1_HH_NUM_VOICE_PARAMS];
    uint8_t chord_engine;       /* sp1_hh_chord_engine_t [0..3] */
    float root_bass_level;
    float stereo_spread;
    uint8_t active_kit;
    uint8_t kit_change_seq;
    uint8_t master_volume;
    uint8_t pad_v;

    /* 4-Track Channel Strip */
    float track_level[SP1_HH_NUM_TRACKS];
    float track_pan[SP1_HH_NUM_TRACKS];
    float track_echo_send[SP1_HH_NUM_TRACKS];
    float track_tone[SP1_HH_NUM_TRACKS];
    float track_duck[SP1_HH_NUM_TRACKS];
} sp1_hh_ui_dsp_params_t;

typedef struct {
    sp1_hh_ui_mode_t mode;
    int8_t prev_held_track;
    uint8_t focused_track;
    bool initialized;
    bool prev_fn_mfx_active;

    uint8_t track_flash[SP1_HH_NUM_TRACKS];
    float pump_meter;
    float brake_rate;

    uint16_t mode_entry_raw[SP1_NUM_FADERS];
    uint16_t last_applied_raw[SP1_NUM_FADERS];
    bool fader_engaged[SP1_NUM_FADERS];
    uint16_t btn_consumed_mask;

    /* Function hold / SP-404 Live MFX Overlay */
    uint32_t fn_held_ms;
    bool fn_mfx_active;
    bool fn_action_used;

    /* Rocker hold repeat */
    uint32_t rocker_hold_ms;
    uint32_t rocker_repeat_ms;

    /* Side LED priority timers & Battery state */
    uint32_t volume_hud_ms;
    uint32_t mode_toast_ms;
    uint32_t battery_toast_ms;
    uint32_t anim_phase_ms;
    float battery_level;
    bool battery_charging;
    bool usb_present;
    bool power_state_seeded;

    /* Track LED temporary parameter meter overlay */
    sp1_hh_meter_style_t meter_style;
    uint32_t meter_ms;
    float meter_norm;
    float meter_bipolar;
    uint8_t meter_slot;
    uint8_t meter_num_slots;
    uint8_t pad_m[2];

    sp1_hh_ui_dsp_params_t dsp;
} sp1_hh_ui_mapper_t;

void sp1_hh_ui_init(sp1_hh_ui_mapper_t *ui);

void sp1_hh_ui_update(sp1_hh_ui_mapper_t *ui,
                      sp1_hh_seq_t *seq,
                      const sp1_controls_snapshot_t *snap);

void sp1_hh_ui_update_ex(sp1_hh_ui_mapper_t *ui,
                         sp1_hh_seq_t *seq,
                         const sp1_controls_snapshot_t *snap,
                         uint32_t dt_ms);

void sp1_hh_ui_set_mode(sp1_hh_ui_mapper_t *ui,
                        const sp1_controls_snapshot_t *snap,
                        sp1_hh_ui_mode_t mode);

sp1_hh_ui_mode_t sp1_hh_ui_get_mode(const sp1_hh_ui_mapper_t *ui);
uint8_t sp1_hh_ui_get_master_volume(const sp1_hh_ui_mapper_t *ui);
const sp1_hh_ui_dsp_params_t *sp1_hh_ui_get_dsp_params(const sp1_hh_ui_mapper_t *ui);

void sp1_hh_ui_set_power_state(sp1_hh_ui_mapper_t *ui,
                               float battery_0_to_1,
                               bool is_charging,
                               bool usb_present);

void sp1_hh_ui_on_triggers(sp1_hh_ui_mapper_t *ui,
                           const sp1_seq_trigger_event_t *triggers,
                           uint32_t trigger_count);

void sp1_hh_ui_set_fx_feedback(sp1_hh_ui_mapper_t *ui,
                               float pump_meter,
                               float brake_rate);

void sp1_hh_ui_render_leds(sp1_hh_ui_mapper_t *ui,
                           const sp1_hh_seq_t *seq,
                           uint32_t dt_ms,
                           sp1_led_frame_t *out_frame);

#ifdef __cplusplus
}
#endif

#endif /* SP1_CORE_HIPHOP_UI_MAPPER_H */
