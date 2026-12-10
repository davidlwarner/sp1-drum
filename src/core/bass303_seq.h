#ifndef SP1_CORE_BASS303_SEQ_H
#define SP1_CORE_BASS303_SEQ_H

/**
 * @file bass303_seq.h
 * @brief Pure C11 303-Style Scale-Quantized Acid Bass Pattern Engine.
 *
 * Real-time & Portability Contract:
 *  - Zero Zephyr headers, zero dynamic allocation, strict C11 / C++17 compatible.
 *  - Zero runtime division in sp1_bass303_seq_resolve_step().
 *  - Static 32-step melodic pattern layered on top of Track 4's Euclidean rhythm.
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SP1_BASS_MAX_STEPS          32U
#define SP1_BASS_NUM_SCALES         6U
#define SP1_BASS_NUM_KITS           4U

#define SP1_BASS_ROOT_MIN           24U     /* C1 (32.70 Hz) */
#define SP1_BASS_ROOT_MAX           48U     /* C3 (130.81 Hz) */
#define SP1_BASS_ROOT_FADER_SPAN    12U     /* C1..B1 (12 semitones) on F1 */
#define SP1_BASS_NOTE_MIN           24U     /* C1 */
#define SP1_BASS_NOTE_MAX           72U     /* C5 */

#define SP1_BASS_STEP_ACCENT        0x01U
#define SP1_BASS_STEP_SLIDE         0x02U

typedef enum {
    SP1_BASS_SCALE_MINOR_PENT = 0,  /* 0, 3, 5, 7, 10 */
    SP1_BASS_SCALE_NAT_MINOR  = 1,  /* 0, 2, 3, 5, 7, 8, 10 */
    SP1_BASS_SCALE_PHRYGIAN   = 2,  /* 0, 1, 3, 5, 7, 8, 10 */
    SP1_BASS_SCALE_DORIAN     = 3,  /* 0, 2, 3, 5, 7, 9, 10 */
    SP1_BASS_SCALE_ACID_OCT5  = 4,  /* 0, 0, 7, 10, 12 */
    SP1_BASS_SCALE_CHROMATIC  = 5   /* 0..11 */
} sp1_bass303_scale_t;

/* Per-step melodic attributes (4 bytes/step, 128 B for 32 steps). */
typedef struct {
    uint8_t degree;         /* Scale degree index [0..11] */
    int8_t octave;          /* Octave offset [-1, 0, +1] */
    uint8_t flags;          /* SP1_BASS_STEP_ACCENT | SP1_BASS_STEP_SLIDE */
    uint8_t accent_thresh;  /* Deterministic per-step roll [0..255] for live density scaling */
} sp1_bass303_step_t;

/* Complete static 303 pattern & generator state (~156 bytes SRAM). */
typedef struct {
    sp1_bass303_step_t steps[SP1_BASS_MAX_STEPS];
    uint32_t rng_state;
    uint32_t seed;
    float octave_spread;            /* [0.0f..1.0f]: 0=flat, 1=jumping +/-1 oct */
    float accent_slide_density;     /* [0.0f..1.0f]: scales accent & slide frequency */
    float gate_len_norm;            /* [0.0f..1.0f]: maps 25%..95% of step duration */
    uint8_t root_note;              /* Base MIDI root [24..48], default 33 (A1) */
    uint8_t scale_idx;              /* sp1_bass303_scale_t [0..5] */
    uint8_t pad[2];
} sp1_bass303_seq_t;

/* Resolved step event handed to Track 4 trigger & MIDI out. */
typedef struct {
    uint8_t midi_note;      /* Clamped [24..72] */
    bool accent;
    bool slide;
} sp1_bass303_note_t;

void sp1_bass303_seq_init(sp1_bass303_seq_t *b);
void sp1_bass303_seq_load_kit_preset(sp1_bass303_seq_t *b, uint8_t kit_idx);

void sp1_bass303_seq_regenerate(sp1_bass303_seq_t *b);
void sp1_bass303_seq_regenerate_with_seed(sp1_bass303_seq_t *b, uint32_t seed);
void sp1_bass303_seq_mutate(sp1_bass303_seq_t *b);

void sp1_bass303_seq_set_root(sp1_bass303_seq_t *b, uint8_t midi_root);
void sp1_bass303_seq_transpose(sp1_bass303_seq_t *b, int8_t semitones);
uint8_t sp1_bass303_seq_get_root(const sp1_bass303_seq_t *b);

void sp1_bass303_seq_set_scale(sp1_bass303_seq_t *b, uint8_t scale_idx);
uint8_t sp1_bass303_seq_get_scale(const sp1_bass303_seq_t *b);

void sp1_bass303_seq_set_octave_spread(sp1_bass303_seq_t *b, float spread_0_to_1);
float sp1_bass303_seq_get_octave_spread(const sp1_bass303_seq_t *b);

void sp1_bass303_seq_set_density(sp1_bass303_seq_t *b, float density_0_to_1);
float sp1_bass303_seq_get_density(const sp1_bass303_seq_t *b);

void sp1_bass303_seq_set_gate_len(sp1_bass303_seq_t *b, float gate_0_to_1);
float sp1_bass303_seq_get_gate_len(const sp1_bass303_seq_t *b);

/* Division-free O(1) resolution of MIDI pitch, accent, and slide for step_index [0..31]. */
void sp1_bass303_seq_resolve_step(const sp1_bass303_seq_t *b,
                                  uint8_t step_index,
                                  sp1_bass303_note_t *out_note);

/* Compute gate length in frames (division-free) given track step duration in frames. */
uint32_t sp1_bass303_seq_compute_gate_frames(const sp1_bass303_seq_t *b,
                                             uint32_t track_step_frames,
                                             bool slide);

#ifdef __cplusplus
}
#endif

#endif /* SP1_CORE_BASS303_SEQ_H */
