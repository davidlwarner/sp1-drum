#ifndef SP1_CORE_DUB_UI_MAPPER_H
#define SP1_CORE_DUB_UI_MAPPER_H

/**
 * @file dub_ui_mapper.h
 * @brief Pure C11 5-Mode Dub Techno Gesture Mapper, Live Dub Moves Overlay,
 *        and Dual 4-LED "Screenless Record" Renderer for SP-1.
 *
 * Hardware-safe contract:
 *  - Play (AIN0) is standalone Start/Stop and NEVER accepted in chords.
 *  - Vol- / Vol+ are 100% standalone Master Volume (+/-8, 800 ms Side LED HUD).
 *  - Fn short-press (< 200 ms) cycles Modes 1 -> 2 -> 3 -> 4 -> 5 -> 1.
 *  - Fn hold while playing (>= 200 ms or chorded) activates Live Dub Moves Overlay.
 *  - Fn hold while stopped (>= 3000 ms) sets poweroff_requested for graceful SYSTEM_OFF.
 *  - Anti-clobber fader latch requires delta >= 64 (~1.6% of 4080 SAADC range).
 *  - Mode 1 (DUB Home) Track LEDs display live echo energy across lines A-D.
 *  - Zero Zephyr headers, zero dynamic allocation, C11 / C++17 compatible.
 */

#include <stdbool.h>
#include <stdint.h>

#include "core/dub_seq.h"
#include "dsp/dub_delay.h"
#include "dsp/dub_voices.h"
#include "hal/hal_controls.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SP1_DUB_UI_BPM_MIN_X100          6000U
#define SP1_DUB_UI_BPM_MAX_X100          18000U
#define SP1_DUB_UI_BPM_FINE_STEP_X100    200U
#define SP1_DUB_UI_BPM_HOLD_STEP_X100    500U
#define SP1_DUB_UI_ROCKER_HOLD_DELAY_MS  350U
#define SP1_DUB_UI_ROCKER_REPEAT_MS      200U

#define SP1_DUB_UI_VOLUME_MIN            0U
#define SP1_DUB_UI_VOLUME_MAX            127U
#define SP1_DUB_UI_VOLUME_DEFAULT        64U
#define SP1_DUB_UI_VOLUME_STEP           8U

#define SP1_DUB_UI_FADER_ENGAGE_DELTA    64

#define SP1_DUB_UI_FN_HOLD_MS            200U
#define SP1_DUB_UI_FN_POWEROFF_MS        3000U
#define SP1_DUB_UI_HOLD_ALL_MS           400U
#define SP1_DUB_UI_DELAY_SETTLE_MS       120U
#define SP1_DUB_UI_VOLUME_HUD_MS         800U
#define SP1_DUB_UI_MODE_TOAST_SOLID_MS   1200U
#define SP1_DUB_UI_MODE_TOAST_BLINK_MS   120U
#define SP1_DUB_UI_MODE_TOAST_TOTAL_MS   (SP1_DUB_UI_MODE_TOAST_SOLID_MS + (4U * SP1_DUB_UI_MODE_TOAST_BLINK_MS))
#define SP1_DUB_UI_BATTERY_TOAST_MS      3000U
#define SP1_DUB_UI_PARAM_METER_FADER_MS  600U
#define SP1_DUB_UI_PARAM_METER_ROCKER_MS 900U
#define SP1_DUB_UI_PURGE_ANIM_MS         320U

typedef enum {
    SP1_DUB_UI_MODE_DUB    = 0, /* Side LED 1: Delay Matrix, Routes, Time, Ratio, Surface, Wow */
    SP1_DUB_UI_MODE_CHORD  = 1, /* Side LED 2: Chord Cutoff, Decay, Root, Voicing, Sub Mutate/Regen */
    SP1_DUB_UI_MODE_GROOVE = 2, /* Side LED 3: Euclidean Hits, Speed, Rotation, Dilla, Length, Swing */
    SP1_DUB_UI_MODE_MIXER  = 3, /* Side LED 4: Track Level, Tone, Pan, Delay Send, Prob, BPM */
    SP1_DUB_UI_MODE_VOICE  = 4, /* Side LEDs 1+4: Voice Macros, Pad Audition, 4 Kits, 4x4 Deep Edit */
    SP1_DUB_UI_MODE_COUNT  = 5
} sp1_dub_ui_mode_t;

typedef enum {
    SP1_DUB_METER_NONE            = 0,
    SP1_DUB_METER_UNBALANCED      = 1,
    SP1_DUB_METER_MIDDLE_BALANCED = 2,
    SP1_DUB_METER_BASE2           = 3,
    SP1_DUB_METER_DISCRETE        = 4
} sp1_dub_meter_style_t;

/* Complete DSP target snapshot driven by Dub UI Mapper. Static RAM: ~200 B. */
typedef struct {
    /* 4-Line Tape Delay Matrix */
    float delay_feedback;           /* [0.0f..0.92f] */
    float delay_cutoff;             /* [0.0f..1.0f] */
    float delay_drive_res;          /* [0.0f..1.0f] */
    float delay_wet;                /* [0.0f..1.0f] */
    float delay_time;               /* [0.0f..1.0f] */
    bool delay_free_dragging;
    uint8_t delay_route;            /* sp1_dub_route_t [0..4] */
    uint8_t delay_ratio_preset;     /* sp1_dub_ratio_preset_t [0..3] */
    uint8_t delay_hold_mode;        /* sp1_dub_hold_mode_t [0..2] */
    uint8_t delay_hold_speed;       /* sp1_dub_hold_speed_t [0..3] */
    bool delay_reverse;
    bool delay_throw;
    uint8_t delay_purge_seq;        /* Increments on Fn+T4 Purge trigger */
    float delay_wow;                /* [0.0f..1.0f] */
    float surface_level;            /* [0.0f..1.0f] Vinyl Crackle + Tape Hiss */

    /* Chord & Voice Parameters */
    float voice_params[SP1_DUB_NUM_TRACKS][SP1_DUB_NUM_VOICE_PARAMS];
    uint8_t chord_engine;           /* sp1_dub_chord_engine_t [0..3] */
    uint8_t chord_voicing;          /* sp1_dub_voicing_t [0..5] */
    uint8_t chord_inversion;        /* [0..3] */
    uint8_t active_kit;             /* [0..3] */
    uint8_t kit_change_seq;         /* Increments on kit load */
    uint8_t master_volume;          /* [0..127], default 64 */
    uint8_t pad_v[2];

    /* 4-Track Mixer Channel Strip */
    float track_level[SP1_DUB_NUM_TRACKS];
    float track_pan[SP1_DUB_NUM_TRACKS];
    float track_delay_send[SP1_DUB_NUM_TRACKS];
    float track_tone[SP1_DUB_NUM_TRACKS];
} sp1_dub_ui_dsp_params_t;

/* Complete 5-Mode Dub UI Mapper & Dual 4-LED State. Static RAM: ~340 B. */
typedef struct {
    sp1_dub_ui_mode_t mode;
    int8_t prev_held_track;
    uint8_t focused_track;
    bool initialized;
    bool prev_fn_moves_active;

    uint8_t track_flash[SP1_DUB_NUM_TRACKS];
    float echo_energy[SP1_DUB_DELAY_LINES];     /* Live A-D echo energy for Mode 1 Track LEDs */

    uint16_t mode_entry_raw[SP1_NUM_FADERS];
    uint16_t last_applied_raw[SP1_NUM_FADERS];
    bool fader_engaged[SP1_NUM_FADERS];
    uint16_t btn_consumed_mask;

    /* Function hold / Dub Moves overlay / Power-off state */
    uint32_t fn_held_ms;
    uint32_t fn_t2_held_ms;
    bool fn_moves_active;
    bool fn_action_used;
    bool fn_t2_long_triggered;
    bool poweroff_requested;

    /* Rocker repeat & delay time drag settle timers */
    uint32_t rocker_hold_ms;
    uint32_t rocker_repeat_ms;
    uint32_t delay_drag_ms;
    uint32_t purge_anim_ms;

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
    sp1_dub_meter_style_t meter_style;
    uint32_t meter_ms;
    float meter_norm;
    float meter_bipolar;
    uint32_t meter_int;
    uint8_t meter_slot;
    uint8_t meter_num_slots;
    uint8_t pad_m[2];

    sp1_dub_ui_dsp_params_t dsp;
} sp1_dub_ui_mapper_t;

/* ── Public Dub UI Mapper API ────────────────────────────────────────────── */

void sp1_dub_ui_init(sp1_dub_ui_mapper_t *ui);

void sp1_dub_ui_update(sp1_dub_ui_mapper_t *ui,
                       sp1_dub_seq_t *seq,
                       const sp1_controls_snapshot_t *snap);

void sp1_dub_ui_update_ex(sp1_dub_ui_mapper_t *ui,
                          sp1_dub_seq_t *seq,
                          const sp1_controls_snapshot_t *snap,
                          uint32_t dt_ms);

void sp1_dub_ui_set_mode(sp1_dub_ui_mapper_t *ui,
                         const sp1_controls_snapshot_t *snap,
                         sp1_dub_ui_mode_t mode);
sp1_dub_ui_mode_t sp1_dub_ui_get_mode(const sp1_dub_ui_mapper_t *ui);

void sp1_dub_ui_set_power_state(sp1_dub_ui_mapper_t *ui,
                                float battery_0_to_1,
                                bool is_charging,
                                bool usb_present);

void sp1_dub_ui_set_echo_energy(sp1_dub_ui_mapper_t *ui,
                                const float energy[SP1_DUB_DELAY_LINES]);

void sp1_dub_ui_on_triggers(sp1_dub_ui_mapper_t *ui,
                            const sp1_seq_trigger_event_t *triggers,
                            uint32_t num_triggers);

void sp1_dub_ui_render_leds(const sp1_dub_ui_mapper_t *ui,
                            const sp1_dub_seq_t *seq,
                            sp1_led_frame_t *out_frame);

const sp1_dub_ui_dsp_params_t *sp1_dub_ui_get_dsp_params(const sp1_dub_ui_mapper_t *ui);
uint8_t sp1_dub_ui_get_master_volume(const sp1_dub_ui_mapper_t *ui);
bool sp1_dub_ui_is_dub_moves_active(const sp1_dub_ui_mapper_t *ui);
bool sp1_dub_ui_poweroff_requested(const sp1_dub_ui_mapper_t *ui);

#ifdef __cplusplus
}
#endif

#endif /* SP1_CORE_DUB_UI_MAPPER_H */
