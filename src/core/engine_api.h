#ifndef SP1_CORE_ENGINE_API_H
#define SP1_CORE_ENGINE_API_H

/**
 * @file engine_api.h
 * @brief Thin variant-agnostic engine adapter separating takt firmware flavors
 *        from app/main.cpp and app/AppStateMachine.cpp (zero #ifdef sprawl).
 *
 * Exactly one implementation file is linked per firmware variant (see flavors.json):
 *  - SP1_APP=drum   -> src/core/engine_drum.c
 *  - SP1_APP=dub    -> src/core/engine_dub.c
 *  - SP1_APP=hiphop -> src/core/engine_hiphop.c
 */

#include <stdbool.h>
#include <stdint.h>

#include "hal/hal_controls.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SP1_ENGINE_VOLUME_DEFAULT 64U

typedef uint32_t (*sp1_engine_cycle_fn_t)(void);

typedef struct {
    uint32_t cyc_seq;
    uint32_t cyc_voices;
    uint32_t cyc_fx;
    uint32_t block_flags;
} sp1_engine_stage_cycles_t;

typedef struct {
    uint8_t mode;
    uint8_t seq_running;
    uint8_t overlay_active;     /* siren_active (drum) or fn_moves_active (dub) */
    uint8_t aux_state;          /* stutter_div (drum) or hold_mode (dub) */
    uint8_t muted_mask;
    uint8_t focused_track;
    uint8_t meter_style;
    uint8_t pad;
    uint32_t volume_hud_ms;
    uint32_t mode_toast_ms;
    uint32_t battery_toast_ms;
    uint32_t meter_ms;
} sp1_engine_ui_snap_t;

const char *sp1_engine_name(void);

void sp1_engine_init(void);
void sp1_engine_reset_ui_latch(void);
void sp1_engine_set_power_state(float battery_0_to_1, bool is_charging, bool usb_present);

void sp1_engine_poll_ui(const sp1_controls_snapshot_t *snap, uint32_t dt_ms);

void sp1_engine_stop_transport(void);
bool sp1_engine_is_running(void);
uint8_t sp1_engine_get_master_volume(void);

/* Fallback sequencer/trigger step when audio DMA is inactive */
void sp1_engine_step_fallback(uint64_t frame, uint32_t num_frames);

/* Hard-RT 48 kHz audio block render (up to SP1_AUDIO_BLOCK_FRAMES) */
void sp1_engine_render_block(uint64_t frame,
                             uint32_t num_frames,
                             int16_t *interleaved_stereo,
                             sp1_engine_cycle_fn_t read_cycles,
                             sp1_engine_stage_cycles_t *out_stage);

void sp1_engine_render_leds(uint32_t dt_ms,
                            sp1_led_frame_t *out_frame,
                            sp1_engine_ui_snap_t *out_snap);

#ifdef __cplusplus
}
#endif

#endif /* SP1_CORE_ENGINE_API_H */
