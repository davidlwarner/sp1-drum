#ifndef SP1_CORE_DUB_SEQ_H
#define SP1_CORE_DUB_SEQ_H

/**
 * @file dub_seq.h
 * @brief Pure C11 Dub Techno Sequencer, Chord Groove Engine, Root-Locked Sub Bass
 *        Phrase Generator, and 4 Built-in Dub Kits for SP-1.
 *
 * Real-time & Portability Contract:
 *  - Reuses clock_sync.h (24 PPQN master/follower) and euclid.h (Bjorklund rhythms).
 *  - Zero Zephyr headers, zero dynamic memory allocation, zero runtime division inside
 *    sp1_dub_seq_process_block().
 *  - C11 / C++17 compatible (extern "C" guards).
 */

#include <stdbool.h>
#include <stdint.h>

#include "core/clock_sync.h"
#include "core/euclid.h"
#include "core/sequencer.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SP1_DUB_SEQ_NUM_TRACKS          4U
#define SP1_DUB_SEQ_SUB_STEPS           16U
#define SP1_DUB_SEQ_MAX_BLOCK_TRIGGERS  16U
#define SP1_DUB_SEQ_PENDING_CAP         32U
#define SP1_DUB_SEQ_MIDI_CLK_CAP        16U
#define SP1_DUB_SEQ_NUM_KITS            4U
#define SP1_DUB_SEQ_SWING_MIN           0.50f
#define SP1_DUB_SEQ_SWING_MAX           0.66f
#define SP1_DUB_SEQ_NUDGE_MAX_MS        35.0f
/* Constant 35 ms (1680 frames @ 48 kHz) lookahead so negative Dilla nudge [-35..0 ms]
 * genuinely pulls hits ahead of the grid across all 4 tracks. */
#define SP1_DUB_SEQ_LOOKAHEAD_FRAMES    1680U

typedef enum {
    SP1_DUB_GROOVE_HAND   = 0,  /* Manual pad / USB-MIDI only */
    SP1_DUB_GROOVE_SKANK  = 1,  /* Classic offbeat 8th skank (steps 2, 6, 10, 14) */
    SP1_DUB_GROOVE_SPARSE = 2,  /* Classic Berlin 2-3 hits/bar (steps 2, 10, 14) */
    SP1_DUB_GROOVE_ONE    = 3,  /* Single bar-1 stab left to echo (step 0) */
    SP1_DUB_GROOVE_EUCLID = 4,  /* Full Bjorklund E(k, n, rot) */
    SP1_DUB_GROOVE_COUNT  = 5
} sp1_dub_chord_groove_t;

/* Per-step locked Sub Bass phrase entry. Static RAM: 4 bytes (64 B for 16 steps). */
typedef struct {
    int8_t interval;            /* Semitone offset from chord root (0, 5, 7, 10, 12) */
    uint8_t flags;              /* bit0: active, bit1: slide, bit2: accent */
    uint8_t gate_steps;         /* Gate length in 16th steps [1..4] */
    uint8_t pad;
} sp1_dub_sub_step_t;

#define SP1_DUB_SUB_FLAG_ACTIVE (1U << 0U)
#define SP1_DUB_SUB_FLAG_SLIDE  (1U << 1U)
#define SP1_DUB_SUB_FLAG_ACCENT (1U << 2U)

/* Per-track sequencer lane. Static RAM: 36 bytes (144 B for 4 tracks). */
typedef struct {
    sp1_euclid_pattern_t euclid;
    uint8_t speed_idx;          /* 0=0.25x(24t), 1=0.5x(12t), 2=1x(6t), 3=1.5x(4t), 4=2x(3t) */
    uint8_t ticks_per_step;     /* Precomputed 24 PPQN ticks per step */
    uint8_t tick_accum;         /* Ticks elapsed in current step */
    uint8_t current_step;       /* Current step index [0..steps-1] */
    float nudge_ms;             /* Dilla microtiming offset [-35.0f..+35.0f] */
    int32_t nudge_frames;       /* Precomputed offset in 48 kHz frames */
    float probability;          /* Hit probability [0.0f..1.0f] */
    bool muted;
    uint8_t pad[3];
} sp1_dub_seq_track_t;

/* Pending manual/MIDI audition trigger. Static RAM: 8 bytes. */
typedef struct {
    uint8_t track;
    uint8_t midi_note;
    uint8_t velocity;
    uint8_t flags;              /* bit0: accent, bit1: slide */
    uint32_t gate_frames;
} sp1_dub_manual_trig_t;

/* Active outgoing USB-MIDI note for scheduled Note Off emission. Static RAM: 16 bytes. */
typedef struct {
    uint64_t off_frame;
    uint8_t status_off;
    uint8_t note;
    bool active;
    uint8_t pad[5];
} sp1_dub_midi_active_t;

/* Deferred outgoing USB-MIDI Clock (0xF8) / Start (0xFA) event aligned to audio grid. */
typedef struct {
    uint64_t sample_frame;
    uint8_t status;
    uint8_t pad[7];
} sp1_dub_midi_clk_evt_t;

/* Complete Dub Sequencer State. Static RAM: ~1.5 KB (zero dynamic allocation). */
typedef struct {
    sp1_clock_sync_t clock;
    sp1_dub_seq_track_t tracks[SP1_DUB_SEQ_NUM_TRACKS];
    sp1_dub_sub_step_t sub_phrase[SP1_DUB_SEQ_SUB_STEPS];

    sp1_dub_manual_trig_t manual_q[8];
    uint8_t manual_count;

    sp1_seq_trigger_event_t pending_q[SP1_DUB_SEQ_PENDING_CAP];
    uint8_t pending_count;

    sp1_dub_midi_clk_evt_t midi_clk_q[SP1_DUB_SEQ_MIDI_CLK_CAP];
    uint8_t midi_clk_count;

    sp1_dub_midi_active_t midi_active[SP1_DUB_SEQ_NUM_TRACKS];

    uint8_t active_kit;         /* [0..3] */
    uint8_t chord_groove;       /* sp1_dub_chord_groove_t [0..4] */
    uint8_t chord_root_midi;    /* Root note [36..72], default 48 (C3) */
    uint8_t sub_octave;         /* 0 = C1..B1 (24..35), 1 = C2..B2 (36..47) */
    bool sub_use_euclid;        /* True once Mode 3 Track 3 Euclidean hits/rot edited */
    uint8_t beat_tick_accum;    /* 0..23 tick counter within current quarter note */
    uint8_t pad_end[2];
    float sub_density;          /* [0.0f..1.0f] */
    float sub_slide_amt;        /* [0.0f..1.0f] */
    float swing;                /* Global swing [0.50f..0.66f] */
    uint32_t rng;               /* Deterministic xorshift32 PRNG */
    uint32_t last_beat_step;    /* Quarter-note beat index [0..3] for Side LED chaser */
} sp1_dub_seq_t;

/* ── Public Dub Sequencer API ────────────────────────────────────────────── */

void sp1_dub_seq_init(sp1_dub_seq_t *seq);
void sp1_dub_seq_load_kit(sp1_dub_seq_t *seq, uint8_t kit_idx);

/* Transport & Clock */
void sp1_dub_seq_start(sp1_dub_seq_t *seq);
void sp1_dub_seq_stop(sp1_dub_seq_t *seq);
bool sp1_dub_seq_is_running(const sp1_dub_seq_t *seq);
void sp1_dub_seq_set_bpm_x100(sp1_dub_seq_t *seq, uint32_t bpm_x100);
uint32_t sp1_dub_seq_get_bpm_x100(const sp1_dub_seq_t *seq);
uint32_t sp1_dub_seq_get_step_frames(const sp1_dub_seq_t *seq);
void sp1_dub_seq_set_swing(sp1_dub_seq_t *seq, float swing_0_50_to_0_66);

/* Chord & Root-Locked Sub Controls */
void sp1_dub_seq_set_chord_root(sp1_dub_seq_t *seq, uint8_t root_midi);
void sp1_dub_seq_transpose_root(sp1_dub_seq_t *seq, int8_t delta_semitones);
void sp1_dub_seq_set_chord_groove(sp1_dub_seq_t *seq, sp1_dub_chord_groove_t groove);
void sp1_dub_seq_set_sub_octave(sp1_dub_seq_t *seq, uint8_t octave_0_or_1);
void sp1_dub_seq_set_sub_density(sp1_dub_seq_t *seq, float density_0_to_1);
void sp1_dub_seq_set_sub_slide(sp1_dub_seq_t *seq, float slide_0_to_1);
void sp1_dub_seq_mutate_sub(sp1_dub_seq_t *seq);
void sp1_dub_seq_regen_sub(sp1_dub_seq_t *seq);

/* Per-Track Groove & Mix Controls */
void sp1_dub_seq_set_track_pulses(sp1_dub_seq_t *seq, uint8_t track, uint8_t pulses);
void sp1_dub_seq_set_track_steps(sp1_dub_seq_t *seq, uint8_t track, uint8_t steps);
void sp1_dub_seq_set_track_rotation(sp1_dub_seq_t *seq, uint8_t track, uint8_t rotation);
void sp1_dub_seq_set_track_speed(sp1_dub_seq_t *seq, uint8_t track, uint8_t speed_idx_0_to_4);
void sp1_dub_seq_set_track_nudge_ms(sp1_dub_seq_t *seq, uint8_t track, float nudge_ms);
void sp1_dub_seq_set_track_prob(sp1_dub_seq_t *seq, uint8_t track, float prob_0_to_1);
void sp1_dub_seq_set_track_mute(sp1_dub_seq_t *seq, uint8_t track, bool muted);
void sp1_dub_seq_toggle_track_mute(sp1_dub_seq_t *seq, uint8_t track);

/* Manual / MIDI Audition Trigger */
void sp1_dub_seq_trigger_manual(sp1_dub_seq_t *seq,
                                uint8_t track,
                                uint8_t midi_note,
                                uint8_t velocity,
                                bool accent);

/**
 * Advance the Dub Sequencer across one 48 kHz audio block and output sample-accurate
 * trigger events (up to max_triggers). Handles incoming USB-MIDI Note On for live Chord
 * Stab auditioning + root locking, and emits outgoing MIDI Note On on Ch 1 (Kick/Perc),
 * Ch 2 (Chord), Ch 3 (Sub).
 */
uint32_t sp1_dub_seq_process_block(sp1_dub_seq_t *seq,
                                   uint64_t block_start_frame,
                                   uint32_t num_frames,
                                   sp1_seq_trigger_event_t *out_triggers,
                                   uint32_t max_triggers);

#ifdef __cplusplus
}
#endif

#endif /* SP1_CORE_DUB_SEQ_H */
