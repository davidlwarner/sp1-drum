#include "core/bass303_seq.h"

#include <stddef.h>
#include <string.h>

/* Flash-resident scale tables (0 B SRAM). */
typedef struct {
    uint8_t length;
    uint8_t intervals[12];
} sp1_bass_scale_def_t;

static const sp1_bass_scale_def_t k_bass_scales[SP1_BASS_NUM_SCALES] = {
    /* 0: Minor Pentatonic */
    { 5U,  { 0U, 3U, 5U, 7U, 10U, 0U, 0U, 0U, 0U, 0U, 0U, 0U } },
    /* 1: Natural Minor (Aeolian) */
    { 7U,  { 0U, 2U, 3U, 5U, 7U, 8U, 10U, 0U, 0U, 0U, 0U, 0U } },
    /* 2: Phrygian (classic dark acid) */
    { 7U,  { 0U, 1U, 3U, 5U, 7U, 8U, 10U, 0U, 0U, 0U, 0U, 0U } },
    /* 3: Dorian (funky/dub acid) */
    { 7U,  { 0U, 2U, 3U, 5U, 7U, 9U, 10U, 0U, 0U, 0U, 0U, 0U } },
    /* 4: Acid Octave-5th (root-heavy classic TB-303) */
    { 5U,  { 0U, 0U, 7U, 10U, 12U, 0U, 0U, 0U, 0U, 0U, 0U, 0U } },
    /* 5: Chromatic */
    { 12U, { 0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 9U, 10U, 11U } },
};

typedef struct {
    uint8_t root_note;
    uint8_t scale_idx;
    float octave_spread;
    float density;
    float gate_len;
    uint32_t seed;
} sp1_bass_kit_preset_t;

static const sp1_bass_kit_preset_t k_bass_kit_presets[SP1_BASS_NUM_KITS] = {
    /* Kit 0: Classic 808/909 + Acid (A1 = 55 Hz, Phrygian) */
    { 33U, (uint8_t)SP1_BASS_SCALE_PHRYGIAN,   0.45f, 0.55f, 0.55f, 0x303A1D01U },
    /* Kit 1: Dry Woody + Tight Sub Acid (G1 = 49 Hz, Minor Pentatonic) */
    { 31U, (uint8_t)SP1_BASS_SCALE_MINOR_PENT, 0.25f, 0.35f, 0.45f, 0x303A1D02U },
    /* Kit 2: Industrial FM + Squelchy Acid (F1 = 43.65 Hz, Phrygian) */
    { 29U, (uint8_t)SP1_BASS_SCALE_PHRYGIAN,   0.75f, 0.80f, 0.65f, 0x303A1D03U },
    /* Kit 3: Lo-Fi Dub + Deep Dub Bass (D1 = 36.7 Hz, Dorian) */
    { 26U, (uint8_t)SP1_BASS_SCALE_DORIAN,     0.30f, 0.40f, 0.70f, 0x303A1D04U },
};

static float clamp01(float x) {
    if (x < 0.0f) {
        return 0.0f;
    }
    if (x > 1.0f) {
        return 1.0f;
    }
    return x;
}

static uint32_t next_u32(uint32_t *state) {
    uint32_t x = *state;
    if (x == 0U) {
        x = 0x3030A5C1U;
    }
    x ^= x << 13U;
    x ^= x >> 17U;
    x ^= x << 5U;
    *state = x;
    return x;
}

/* Division-free bounded index in [0..mod-1] for small mod in [1..12]. */
static uint8_t wrap_small(uint8_t val, uint8_t mod) {
    if (mod == 0U) {
        return 0U;
    }
    while (val >= mod) {
        val = (uint8_t)(val - mod);
    }
    return val;
}

static void fill_step_from_rng(sp1_bass303_step_t *st, uint8_t step_idx, uint32_t *rng) {
    const uint32_t r0 = next_u32(rng);
    const uint32_t r1 = next_u32(rng);

    /* Anchor step 0 on root degree for strong downbeat gravity; weight other steps
     * toward root/lower scale degrees with occasional upper passing tones. */
    if (step_idx == 0U) {
        st->degree = 0U;
        st->octave = 0;
    } else {
        const uint8_t bucket = (uint8_t)(r0 & 0x0FU);
        if (bucket < 5U) {
            st->degree = 0U; /* Root anchor */
        } else if (bucket < 8U) {
            st->degree = 1U;
        } else if (bucket < 11U) {
            st->degree = 2U;
        } else if (bucket < 13U) {
            st->degree = 3U;
        } else {
            st->degree = (uint8_t)((r0 >> 8U) & 0x0FU);
        }

        /* Octave candidate in {-1, 0, +1}, gated at resolve time by octave_spread */
        const uint8_t oct_roll = (uint8_t)((r0 >> 16U) & 0x07U);
        if (oct_roll == 0U) {
            st->octave = -1;
        } else if (oct_roll <= 2U) {
            st->octave = 1;
        } else {
            st->octave = 0;
        }
    }

    st->accent_thresh = (uint8_t)(r1 & 0xFFU);

    uint8_t flags = 0U;
    if ((r1 & 0x0000FF00U) < 0x00006800U) {
        flags |= SP1_BASS_STEP_ACCENT;
    }
    if ((r1 & 0x00FF0000U) < 0x00580000U) {
        flags |= SP1_BASS_STEP_SLIDE;
    }
    /* Downbeat accent bias */
    if (step_idx == 0U) {
        flags |= SP1_BASS_STEP_ACCENT;
        flags &= (uint8_t)(~SP1_BASS_STEP_SLIDE);
    }
    st->flags = flags;
}

static void generate_pattern(sp1_bass303_seq_t *b, uint32_t seed) {
    b->seed = (seed == 0U) ? 0x303A1D01U : seed;
    uint32_t gen_rng = b->seed;
    for (uint8_t i = 0U; i < SP1_BASS_MAX_STEPS; ++i) {
        fill_step_from_rng(&b->steps[i], i, &gen_rng);
    }
    b->rng_state = gen_rng;
}

void sp1_bass303_seq_init(sp1_bass303_seq_t *b) {
    if (b == NULL) {
        return;
    }
    memset(b, 0, sizeof(*b));
    sp1_bass303_seq_load_kit_preset(b, 0U);
}

void sp1_bass303_seq_load_kit_preset(sp1_bass303_seq_t *b, uint8_t kit_idx) {
    if (b == NULL) {
        return;
    }
    const uint8_t idx = (kit_idx < SP1_BASS_NUM_KITS) ? kit_idx : 0U;
    const sp1_bass_kit_preset_t *p = &k_bass_kit_presets[idx];
    b->root_note = p->root_note;
    b->scale_idx = p->scale_idx;
    b->octave_spread = p->octave_spread;
    b->accent_slide_density = p->density;
    b->gate_len_norm = p->gate_len;
    generate_pattern(b, p->seed);
}

void sp1_bass303_seq_regenerate(sp1_bass303_seq_t *b) {
    if (b == NULL) {
        return;
    }
    const uint32_t next_seed = next_u32(&b->rng_state) ^ (b->seed + 0x9E3779B9U);
    generate_pattern(b, next_seed);
}

void sp1_bass303_seq_regenerate_with_seed(sp1_bass303_seq_t *b, uint32_t seed) {
    if (b == NULL) {
        return;
    }
    generate_pattern(b, seed);
}

void sp1_bass303_seq_mutate(sp1_bass303_seq_t *b) {
    if (b == NULL) {
        return;
    }
    /* Mutate 2 non-downbeat steps (preserving step 0 anchor) so the groove evolves smoothly. */
    for (uint8_t m = 0U; m < 2U; ++m) {
        const uint32_t r = next_u32(&b->rng_state);
        uint8_t idx = (uint8_t)(r & (SP1_BASS_MAX_STEPS - 1U));
        if (idx == 0U) {
            idx = 1U;
        }
        fill_step_from_rng(&b->steps[idx], idx, &b->rng_state);
    }
}

void sp1_bass303_seq_set_root(sp1_bass303_seq_t *b, uint8_t midi_root) {
    if (b == NULL) {
        return;
    }
    if (midi_root < SP1_BASS_ROOT_MIN) {
        midi_root = SP1_BASS_ROOT_MIN;
    } else if (midi_root > SP1_BASS_ROOT_MAX) {
        midi_root = SP1_BASS_ROOT_MAX;
    }
    b->root_note = midi_root;
}

void sp1_bass303_seq_transpose(sp1_bass303_seq_t *b, int8_t semitones) {
    if (b == NULL || semitones == 0) {
        return;
    }
    int32_t next = (int32_t)b->root_note + (int32_t)semitones;
    if (next < (int32_t)SP1_BASS_ROOT_MIN) {
        next = (int32_t)SP1_BASS_ROOT_MIN;
    } else if (next > (int32_t)SP1_BASS_ROOT_MAX) {
        next = (int32_t)SP1_BASS_ROOT_MAX;
    }
    b->root_note = (uint8_t)next;
}

uint8_t sp1_bass303_seq_get_root(const sp1_bass303_seq_t *b) {
    return (b != NULL) ? b->root_note : 33U;
}

void sp1_bass303_seq_set_scale(sp1_bass303_seq_t *b, uint8_t scale_idx) {
    if (b == NULL) {
        return;
    }
    if (scale_idx >= SP1_BASS_NUM_SCALES) {
        scale_idx = (uint8_t)(SP1_BASS_NUM_SCALES - 1U);
    }
    b->scale_idx = scale_idx;
}

uint8_t sp1_bass303_seq_get_scale(const sp1_bass303_seq_t *b) {
    return (b != NULL) ? b->scale_idx : 0U;
}

void sp1_bass303_seq_set_octave_spread(sp1_bass303_seq_t *b, float spread_0_to_1) {
    if (b == NULL) {
        return;
    }
    b->octave_spread = clamp01(spread_0_to_1);
}

float sp1_bass303_seq_get_octave_spread(const sp1_bass303_seq_t *b) {
    return (b != NULL) ? b->octave_spread : 0.45f;
}

void sp1_bass303_seq_set_density(sp1_bass303_seq_t *b, float density_0_to_1) {
    if (b == NULL) {
        return;
    }
    b->accent_slide_density = clamp01(density_0_to_1);
}

float sp1_bass303_seq_get_density(const sp1_bass303_seq_t *b) {
    return (b != NULL) ? b->accent_slide_density : 0.55f;
}

void sp1_bass303_seq_set_gate_len(sp1_bass303_seq_t *b, float gate_0_to_1) {
    if (b == NULL) {
        return;
    }
    b->gate_len_norm = clamp01(gate_0_to_1);
}

float sp1_bass303_seq_get_gate_len(const sp1_bass303_seq_t *b) {
    return (b != NULL) ? b->gate_len_norm : 0.55f;
}

void sp1_bass303_seq_resolve_step(const sp1_bass303_seq_t *b,
                                  uint8_t step_index,
                                  sp1_bass303_note_t *out_note) {
    if (out_note == NULL) {
        return;
    }
    if (b == NULL) {
        out_note->midi_note = 33U;
        out_note->accent = false;
        out_note->slide = false;
        return;
    }

    const uint8_t idx = (uint8_t)(step_index & (SP1_BASS_MAX_STEPS - 1U));
    const sp1_bass303_step_t *st = &b->steps[idx];
    const uint8_t sc_idx = (b->scale_idx < SP1_BASS_NUM_SCALES) ? b->scale_idx : 0U;
    const sp1_bass_scale_def_t *sc = &k_bass_scales[sc_idx];

    const uint8_t deg = wrap_small(st->degree, sc->length);
    int32_t note = (int32_t)b->root_note + (int32_t)sc->intervals[deg];

    /* Apply octave jump scaled continuously by octave_spread */
    if (st->octave != 0 && b->octave_spread > 0.05f) {
        const uint8_t oct_gate = (uint8_t)(b->octave_spread * 255.0f);
        if (st->accent_thresh <= oct_gate) {
            note += (int32_t)st->octave * 12;
            /* At high spread (> 0.80), allow occasional +2 octave acid screech */
            if (st->octave > 0 && b->octave_spread > 0.80f && (st->accent_thresh < 48U)) {
                note += 12;
            }
        }
    }

    if (note < (int32_t)SP1_BASS_NOTE_MIN) {
        note += 12;
        if (note < (int32_t)SP1_BASS_NOTE_MIN) {
            note = (int32_t)SP1_BASS_NOTE_MIN;
        }
    } else if (note > (int32_t)SP1_BASS_NOTE_MAX) {
        note -= 12;
        if (note > (int32_t)SP1_BASS_NOTE_MAX) {
            note = (int32_t)SP1_BASS_NOTE_MAX;
        }
    }

    out_note->midi_note = (uint8_t)note;

    /* Live Accent & Slide scaling by accent_slide_density:
     *  - density = 0.0 -> dry straight bass (no accent/slide)
     *  - density = 0.5 -> default musical pattern density
     *  - density = 1.0 -> heavy squelchy acid accents + frequent slides */
    const uint8_t dens_u8 = (uint8_t)(b->accent_slide_density * 255.0f + 0.5f);
    if (dens_u8 == 0U) {
        out_note->accent = false;
        out_note->slide = false;
    } else {
        const bool base_acc = (st->flags & SP1_BASS_STEP_ACCENT) != 0U;
        const bool base_sld = (st->flags & SP1_BASS_STEP_SLIDE) != 0U;

        const uint8_t acc_cut = (uint8_t)((uint32_t)dens_u8 * (base_acc ? 255U : 110U) >> 8U);
        const uint8_t sld_cut = (uint8_t)((uint32_t)dens_u8 * (base_sld ? 235U : 95U) >> 8U);

        out_note->accent = (st->accent_thresh < acc_cut) || (idx == 0U && dens_u8 >= 64U);
        out_note->slide = (idx != 0U) && (((uint8_t)(st->accent_thresh ^ 0x5AU)) < sld_cut);
    }
}

uint32_t sp1_bass303_seq_compute_gate_frames(const sp1_bass303_seq_t *b,
                                             uint32_t track_step_frames,
                                             bool slide) {
    if (track_step_frames < 96U) {
        track_step_frames = 96U;
    }
    if (slide) {
        /* Slide holds gate past the next step boundary (~115%) for legato overlap. */
        return track_step_frames + (track_step_frames >> 3U);
    }
    const float g = (b != NULL) ? b->gate_len_norm : 0.55f;
    const float ratio = 0.25f + (0.70f * g); /* 25%..95% of step duration */
    uint32_t frames = (uint32_t)((float)track_step_frames * ratio);
    if (frames < 96U) {
        frames = 96U;
    }
    return frames;
}
