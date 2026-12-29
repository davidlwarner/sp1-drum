#ifndef SP1_CORE_HIPHOP_SEQ_H
#define SP1_CORE_HIPHOP_SEQ_H

/**
 * @file hiphop_seq.h
 * @brief Pure C11 Lo-Fi Hip-Hop Sequencer with 4-Bar Jazz Chord Progressions,
 *        MPC/J Dilla Pocket Micro-Timing, Ghost-Note Groove Templates, and
 *        Euclidean Density Morphing for takt-hiphop.
 *
 * Real-Time & Portability Contract:
 *  - Reuses clock_sync.h (24 PPQN master/follower) and euclid.h (Bjorklund).
 *  - Zero Zephyr headers, zero dynamic memory allocation, strict C11 / C++17 compatible.
 */

#include <stdbool.h>
#include <stdint.h>

#include "core/clock_sync.h"
#include "core/euclid.h"
#include "core/sequencer.h"
#include "dsp/hiphop_voices.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SP1_HH_SEQ_NUM_TRACKS          4U
#define SP1_HH_SEQ_NUM_KITS            4U
#define SP1_HH_SEQ_PROG_COUNT          6U
#define SP1_HH_SEQ_PROG_BARS           4U
#define SP1_HH_SEQ_TEMPLATE_STEPS      16U
#define SP1_HH_SEQ_MAX_BLOCK_TRIGGERS  16U
#define SP1_HH_SEQ_PENDING_CAP         32U
#define SP1_HH_SEQ_MIDI_CLK_CAP        16U

#define SP1_HH_SEQ_SWING_MIN           0.50f
#define SP1_HH_SEQ_SWING_MAX           0.70f
#define SP1_HH_SEQ_NUDGE_MAX_MS        35.0f
/* Constant 35 ms (1680 frames @ 48 kHz) lookahead for authentic +/-35 ms Dilla pocket */
#define SP1_HH_SEQ_LOOKAHEAD_FRAMES    1680U

typedef enum {
    SP1_HH_PROG_DILLA_2516   = 0, /* Dm9 -> G9 -> Cmaj9 -> Am9 */
    SP1_HH_PROG_BOOMBAP_90S  = 1, /* Cm9 -> Abmaj7 -> Fm9 -> G9 */
    SP1_HH_PROG_MIDNIGHT     = 2, /* Fm9 -> Cm9 -> Abmaj7 -> Gsus4 */
    SP1_HH_PROG_GOLDEN_ERA   = 3, /* Cm7 -> Bbmaj7 -> Abmaj7 -> Bbmaj9 */
    SP1_HH_PROG_SOUL_RHODES  = 4, /* Cmaj9 -> Am9 -> Dm9 -> G9 */
    SP1_HH_PROG_DUSTY_808    = 5, /* Cm9 -> Fm9 -> Gm7 -> Cm9 */
    SP1_HH_PROG_COUNT        = 6
} sp1_hh_progression_t;

typedef enum {
    SP1_HH_CHORD_RHYTHM_CHOP   = 0, /* Syncopated MPC chop (steps 0, 6, 10, 14) */
    SP1_HH_CHORD_RHYTHM_SOUL   = 1, /* Warm neo-soul 2-hit bar (steps 0, 10) */
    SP1_HH_CHORD_RHYTHM_SPARSE = 2, /* Downbeat + late pickup (steps 0, 14) */
    SP1_HH_CHORD_RHYTHM_PAD    = 3, /* Whole-bar lush sustain (step 0) */
    SP1_HH_CHORD_RHYTHM_COUNT  = 4
} sp1_hh_chord_rhythm_t;

typedef struct {
    int8_t root_offset;         /* Semitone offset from active key root */
    uint8_t voicing;            /* sp1_hh_voicing_t */
} sp1_hh_chord_slot_t;

typedef struct {
    sp1_euclid_pattern_t euclid;
    uint8_t template_vel[SP1_HH_SEQ_TEMPLATE_STEPS]; /* 0=off, 1=ghost, 2=norm, 3=accent */
    uint8_t current_step;       /* [0..steps-1] */
    uint8_t tick_accum;         /* 0..5 ticks per 16th step */
    uint8_t rotation;
    uint8_t steps;              /* [1..32], default 16 */
    float density;              /* [0..1]: 0.50=kit template, <0.5=thin, >0.5=Euclidean fills */
    float nudge_ms;             /* Dilla pocket offset [-35..+35 ms] */
    int32_t nudge_frames;
    float ghost_prob;           /* Ghost/hit probability [0..1] */
    bool muted;
    uint8_t pad[3];
} sp1_hh_seq_track_t;

typedef struct {
    uint8_t track;
    uint8_t midi_note;
    uint8_t voicing_or_step;
    uint8_t velocity;
    bool accent;
    uint8_t pad[3];
} sp1_hh_manual_trig_t;

typedef struct {
    uint64_t off_frame;
    uint8_t status_off;
    uint8_t note;
    bool active;
    uint8_t pad[5];
} sp1_hh_midi_active_t;

typedef struct {
    uint64_t sample_frame;
    uint8_t status;
    uint8_t pad[7];
} sp1_hh_midi_clk_evt_t;

typedef struct {
    sp1_clock_sync_t clock;
    sp1_hh_seq_track_t tracks[SP1_HH_SEQ_NUM_TRACKS];

    sp1_hh_manual_trig_t manual_q[8];
    uint8_t manual_count;

    sp1_seq_trigger_event_t pending_q[SP1_HH_SEQ_PENDING_CAP];
    uint8_t pending_count;

    sp1_hh_midi_clk_evt_t midi_clk_q[SP1_HH_SEQ_MIDI_CLK_CAP];
    uint8_t midi_clk_count;

    sp1_hh_midi_active_t midi_active[SP1_HH_SEQ_NUM_TRACKS];

    uint8_t active_kit;         /* [0..3] */
    uint8_t progression;        /* sp1_hh_progression_t [0..5] */
    uint8_t chord_rhythm;       /* sp1_hh_chord_rhythm_t [0..3] */
    uint8_t key_root_midi;      /* [36..72], default 48 (C3) */
    uint8_t active_chord_bar;   /* [0..3] current chord slot in 4-bar phrase */
    uint8_t beat_tick_accum;    /* 0..23 ticks per quarter note */
    bool drum_drop_active;      /* Momentary Fn + T3 mutes tracks 0..2 */
    uint8_t pad_end;

    float swing;                /* Global MPC swing [0.50f..0.70f] */
    uint32_t rng;
    uint32_t last_beat_step;    /* [0..3] quarter-note beat for Side LED chaser */
    uint32_t global_16th;       /* Running 16th-note counter for 4-bar progression */
} sp1_hh_seq_t;

void sp1_hh_seq_init(sp1_hh_seq_t *seq);
void sp1_hh_seq_load_kit(sp1_hh_seq_t *seq, uint8_t kit_idx);

/* Transport & Clock */
void sp1_hh_seq_start(sp1_hh_seq_t *seq);
void sp1_hh_seq_stop(sp1_hh_seq_t *seq);
bool sp1_hh_seq_is_running(const sp1_hh_seq_t *seq);
void sp1_hh_seq_set_bpm_x100(sp1_hh_seq_t *seq, uint32_t bpm_x100);
uint32_t sp1_hh_seq_get_bpm_x100(const sp1_hh_seq_t *seq);
uint32_t sp1_hh_seq_get_step_frames(const sp1_hh_seq_t *seq);
void sp1_hh_seq_set_swing(sp1_hh_seq_t *seq, float swing_0_50_to_0_70);

/* Harmonic / Progression / Chop Controls */
void sp1_hh_seq_set_key_root(sp1_hh_seq_t *seq, uint8_t root_midi);
void sp1_hh_seq_transpose_key(sp1_hh_seq_t *seq, int8_t delta_semitones);
void sp1_hh_seq_set_progression(sp1_hh_seq_t *seq, sp1_hh_progression_t prog);
void sp1_hh_seq_set_chord_rhythm(sp1_hh_seq_t *seq, sp1_hh_chord_rhythm_t rhythm);
void sp1_hh_seq_get_chord_slot(const sp1_hh_seq_t *seq,
                               uint8_t bar_0_to_3,
                               uint8_t *out_root_midi,
                               sp1_hh_voicing_t *out_voicing);

/* Per-Track Groove & Dilla Pocket Controls */
void sp1_hh_seq_set_track_density(sp1_hh_seq_t *seq, uint8_t track, float density_0_to_1);
void sp1_hh_seq_set_track_nudge_ms(sp1_hh_seq_t *seq, uint8_t track, float nudge_ms);
void sp1_hh_seq_set_track_ghost_prob(sp1_hh_seq_t *seq, uint8_t track, float prob_0_to_1);
void sp1_hh_seq_set_track_rotation(sp1_hh_seq_t *seq, uint8_t track, uint8_t rotation);
void sp1_hh_seq_set_track_steps(sp1_hh_seq_t *seq, uint8_t track, uint8_t steps);
void sp1_hh_seq_set_track_muted(sp1_hh_seq_t *seq, uint8_t track, bool muted);
bool sp1_hh_seq_toggle_track_muted(sp1_hh_seq_t *seq, uint8_t track);
void sp1_hh_seq_set_drum_drop(sp1_hh_seq_t *seq, bool active);

/* Manual Pad Audition & MPC Chord Chop Pads */
void sp1_hh_seq_trigger_manual(sp1_hh_seq_t *seq, uint8_t track, uint8_t velocity);
void sp1_hh_seq_trigger_chord_slot(sp1_hh_seq_t *seq, uint8_t bar_0_to_3, uint8_t velocity);

/* Block Processing */
uint32_t sp1_hh_seq_process_block(sp1_hh_seq_t *seq,
                                  uint64_t block_start_frame,
                                  uint32_t num_frames,
                                  sp1_seq_trigger_event_t *out_triggers,
                                  uint32_t max_triggers);

#ifdef __cplusplus
}
#endif

#endif /* SP1_CORE_HIPHOP_SEQ_H */
