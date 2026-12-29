#include "core/hiphop_seq.h"

#include <math.h>
#include <string.h>

#include "hal/hal_midi.h"

#define SP1_HH_TICKS_PER_16TH    6U
#define SP1_HH_TICKS_PER_BEAT    24U
#define SP1_HH_FRAMES_PER_MS     48.0f
#define SP1_HH_VEL_GHOST         44U
#define SP1_HH_VEL_NORM          96U
#define SP1_HH_VEL_ACCENT        122U
#define SP1_HH_MIDI_DRUM_CH      0U   /* Ch 1 */
#define SP1_HH_MIDI_CHORD_CH     1U   /* Ch 2 */
#define SP1_HH_MIDI_GATE_FRAMES  2400U

/* 6 curated 4-bar jazz / lo-fi chord progressions: [prog][bar 0..3] */
static const sp1_hh_chord_slot_t k_hh_progressions[SP1_HH_PROG_COUNT][SP1_HH_SEQ_PROG_BARS] = {
    /* 0: Dilla ii-V-I-vi (Dm9 -> G9 -> Cmaj9 -> Am9) */
    {
        { 2, SP1_HH_VOICING_MIN9 },
        { 7, SP1_HH_VOICING_DOM9 },
        { 0, SP1_HH_VOICING_MAJ9 },
        { 9, SP1_HH_VOICING_MIN9 }
    },
    /* 1: 90s Boom-Bap (Cm9 -> Abmaj7 -> Fm9 -> G9) */
    {
        { 0, SP1_HH_VOICING_MIN9 },
        { 8, SP1_HH_VOICING_MAJ7 },
        { 5, SP1_HH_VOICING_MIN9 },
        { 7, SP1_HH_VOICING_DOM9 }
    },
    /* 2: Midnight Lo-Fi (Fm9 -> Cm9 -> Abmaj7 -> Gsus4) */
    {
        { 5, SP1_HH_VOICING_MIN9 },
        { 0, SP1_HH_VOICING_MIN9 },
        { 8, SP1_HH_VOICING_MAJ7 },
        { 7, SP1_HH_VOICING_SUS4 }
    },
    /* 3: Golden Era (Cm7 -> Bbmaj7 -> Abmaj7 -> Bbmaj9) */
    {
        {  0, SP1_HH_VOICING_MIN7 },
        { 10, SP1_HH_VOICING_MAJ7 },
        {  8, SP1_HH_VOICING_MAJ7 },
        { 10, SP1_HH_VOICING_MAJ9 }
    },
    /* 4: Soulful Rhodes (Cmaj9 -> Am9 -> Dm9 -> G9) */
    {
        { 0, SP1_HH_VOICING_MAJ9 },
        { 9, SP1_HH_VOICING_MIN9 },
        { 2, SP1_HH_VOICING_MIN9 },
        { 7, SP1_HH_VOICING_DOM9 }
    },
    /* 5: Dusty 808 Soul (Cm9 -> Fm9 -> Gm7 -> Cm9) */
    {
        { 0, SP1_HH_VOICING_MIN9 },
        { 5, SP1_HH_VOICING_MIN9 },
        { 7, SP1_HH_VOICING_MIN7 },
        { 0, SP1_HH_VOICING_MIN9 }
    }
};

/* Chord rhythmic hit templates per 16-step bar: 0=off, 1=ghost, 2=norm, 3=accent */
static const uint8_t k_hh_chord_rhythms[SP1_HH_CHORD_RHYTHM_COUNT][SP1_HH_SEQ_TEMPLATE_STEPS] = {
    /* CHOP: syncopated MPC chop feel */
    { 3, 0, 0, 0,  0, 0, 2, 0,  0, 0, 2, 0,  0, 0, 1, 0 },
    /* SOUL: warm neo-soul 2-hit bar */
    { 3, 0, 0, 0,  0, 0, 0, 0,  0, 0, 2, 0,  0, 0, 0, 0 },
    /* SPARSE: downbeat + late pickup */
    { 3, 0, 0, 0,  0, 0, 0, 0,  0, 0, 0, 0,  0, 0, 2, 0 },
    /* PAD: whole-bar sustain */
    { 3, 0, 0, 0,  0, 0, 0, 0,  0, 0, 0, 0,  0, 0, 0, 0 }
};

typedef struct {
    uint32_t bpm_x100;
    float swing;
    uint8_t key_root_midi;
    uint8_t progression;
    uint8_t chord_rhythm;
    float nudge_ms[SP1_HH_SEQ_NUM_TRACKS];
    uint8_t vel_tpl[3][SP1_HH_SEQ_TEMPLATE_STEPS]; /* Kick, Snare, Hat */
} hh_kit_preset_t;

static const hh_kit_preset_t k_hh_kits[SP1_HH_SEQ_NUM_KITS] = {
    /* Kit 0: 90s Boom-Bap (90 BPM, C, 58% swing) */
    {
        9000U, 0.58f, 48U, SP1_HH_PROG_BOOMBAP_90S, SP1_HH_CHORD_RHYTHM_CHOP,
        { 0.0f, 6.0f, 12.0f, 4.0f },
        {
            { 3, 0, 0, 0,  0, 0, 0, 2,  0, 0, 3, 0,  0, 0, 0, 1 }, /* Kick */
            { 0, 0, 0, 0,  3, 0, 0, 1,  0, 1, 0, 0,  3, 0, 0, 0 }, /* Snare */
            { 2, 0, 2, 0,  2, 0, 2, 1,  2, 0, 2, 0,  2, 0, 2, 1 }  /* Hat */
        }
    },
    /* Kit 1: Dilla Donuts (86 BPM, F, 64% drunk swing + heavy late snare/hat) */
    {
        8600U, 0.64f, 53U, SP1_HH_PROG_DILLA_2516, SP1_HH_CHORD_RHYTHM_SOUL,
        { -4.0f, 18.0f, 15.0f, 8.0f },
        {
            { 3, 0, 0, 1,  0, 0, 2, 0,  0, 2, 0, 0,  0, 0, 2, 0 },
            { 0, 0, 0, 0,  3, 0, 0, 1,  0, 0, 0, 1,  3, 0, 0, 1 },
            { 2, 1, 2, 0,  2, 1, 2, 1,  2, 0, 2, 1,  2, 1, 2, 0 }
        }
    },
    /* Kit 2: Midnight Lo-Fi (78 BPM, Eb, 56% gentle swing, sparse rim & shaker) */
    {
        7800U, 0.56f, 51U, SP1_HH_PROG_MIDNIGHT, SP1_HH_CHORD_RHYTHM_PAD,
        { 0.0f, 10.0f, 14.0f, 0.0f },
        {
            { 3, 0, 0, 0,  0, 0, 0, 0,  2, 0, 0, 1,  0, 0, 0, 0 },
            { 0, 0, 0, 0,  2, 0, 0, 0,  0, 0, 1, 0,  3, 0, 0, 0 },
            { 2, 0, 1, 0,  2, 0, 1, 0,  2, 0, 1, 0,  2, 0, 1, 1 }
        }
    },
    /* Kit 3: Dusty 808 Soul (94 BPM, G, 60% bounce, rolling 808 + crisp clap-snare) */
    {
        9400U, 0.60f, 55U, SP1_HH_PROG_DUSTY_808, SP1_HH_CHORD_RHYTHM_SPARSE,
        { 0.0f, 4.0f, 8.0f, 2.0f },
        {
            { 3, 0, 0, 0,  0, 0, 2, 0,  0, 0, 3, 0,  0, 2, 0, 0 },
            { 0, 0, 0, 0,  3, 0, 0, 0,  0, 0, 0, 1,  3, 0, 0, 0 },
            { 2, 1, 2, 1,  2, 0, 2, 1,  2, 1, 2, 1,  2, 0, 2, 1 }
        }
    }
};

static inline float hh_seq_clampf(float x, float lo, float hi) {
    if (x < lo) { return lo; }
    if (x > hi) { return hi; }
    return x;
}

static uint32_t hh_seq_rng_next(sp1_hh_seq_t *seq) {
    uint32_t x = seq->rng;
    if (x == 0U) { x = 0x51A7F3C9U; }
    x ^= x << 13U;
    x ^= x >> 17U;
    x ^= x << 5U;
    seq->rng = x;
    return x;
}

static float hh_seq_rng_unit(sp1_hh_seq_t *seq) {
    return (float)(hh_seq_rng_next(seq) >> 8U) * (1.0f / 16777216.0f);
}

static void hh_seq_rebuild_euclid(sp1_hh_seq_track_t *tr) {
    const uint8_t steps = (tr->steps < 1U) ? 1U : ((tr->steps > 32U) ? 32U : tr->steps);
    uint8_t pulses = (uint8_t)(tr->density * (float)steps + 0.5f);
    if (pulses > steps) {
        pulses = steps;
    }
    sp1_euclid_pattern_set(&tr->euclid, pulses, steps, tr->rotation);
}

static void hh_seq_midi_rx_cb(const sp1_midi_msg_t *msg, void *user_ctx) {
    sp1_hh_seq_t *seq = (sp1_hh_seq_t *)user_ctx;
    if (seq == NULL || msg == NULL) {
        return;
    }
    const uint8_t status_hi = msg->status & 0xF0U;
    if (status_hi == 0x90U && msg->data2 > 0U) {
        /* Incoming MIDI note re-roots and triggers a live chord stab */
        uint8_t note = msg->data1;
        if (note < 36U) { note = 36U; }
        if (note > 72U) { note = 72U; }
        seq->key_root_midi = note;
        if (seq->manual_count < 8U) {
            sp1_hh_manual_trig_t *m = &seq->manual_q[seq->manual_count++];
            m->track = SP1_HH_TRACK_CHORD;
            m->midi_note = note;
            m->voicing_or_step = k_hh_progressions[seq->progression][seq->active_chord_bar].voicing;
            m->velocity = msg->data2;
            m->accent = (msg->data2 >= 108U);
        }
    }
}

void sp1_hh_seq_init(sp1_hh_seq_t *seq) {
    if (seq == NULL) {
        return;
    }
    memset(seq, 0, sizeof(*seq));
    sp1_clock_init(&seq->clock);
    seq->clock.defer_midi_tx = true;
    sp1_clock_set_midi_passthrough(&seq->clock, hh_seq_midi_rx_cb, seq);

    seq->rng = 0xD111A909U;
    for (uint8_t t = 0U; t < SP1_HH_SEQ_NUM_TRACKS; ++t) {
        seq->tracks[t].steps = 16U;
        seq->tracks[t].density = 0.50f;
        seq->tracks[t].ghost_prob = 0.90f;
    }

    sp1_hh_seq_load_kit(seq, 0U);
}

void sp1_hh_seq_load_kit(sp1_hh_seq_t *seq, uint8_t kit_idx) {
    if (seq == NULL) {
        return;
    }
    if (kit_idx >= SP1_HH_SEQ_NUM_KITS) {
        kit_idx = 0U;
    }
    seq->active_kit = kit_idx;
    const hh_kit_preset_t *kit = &k_hh_kits[kit_idx];

    sp1_clock_set_bpm_x100(&seq->clock, kit->bpm_x100);
    seq->swing = kit->swing;
    seq->key_root_midi = kit->key_root_midi;
    seq->progression = kit->progression;
    seq->chord_rhythm = kit->chord_rhythm;

    for (uint8_t t = 0U; t < SP1_HH_SEQ_NUM_TRACKS; ++t) {
        sp1_hh_seq_track_t *tr = &seq->tracks[t];
        tr->steps = 16U;
        tr->rotation = 0U;
        tr->density = 0.50f;
        tr->ghost_prob = 0.92f;
        tr->muted = false;
        sp1_hh_seq_set_track_nudge_ms(seq, t, kit->nudge_ms[t]);

        if (t < 3U) {
            memcpy(tr->template_vel, kit->vel_tpl[t], SP1_HH_SEQ_TEMPLATE_STEPS);
        } else {
            memcpy(tr->template_vel,
                   k_hh_chord_rhythms[seq->chord_rhythm],
                   SP1_HH_SEQ_TEMPLATE_STEPS);
        }
        hh_seq_rebuild_euclid(tr);
    }
}

static void hh_seq_flush_midi_notes_off(sp1_hh_seq_t *seq, uint64_t sample_frame) {
    const uint32_t ts_us = (sample_frame > 0U) ? sp1_clock_frame_to_us(sample_frame) : 0U;
    for (uint8_t t = 0U; t < SP1_HH_SEQ_NUM_TRACKS; ++t) {
        if (seq->midi_active[t].active) {
            sp1_midi_msg_t off = {
                .timestamp_us = ts_us,
                .status = seq->midi_active[t].status_off,
                .data1 = seq->midi_active[t].note,
                .data2 = 0U,
                .length = 3U
            };
            (void)sp1_hal_midi_send(&off);
            seq->midi_active[t].active = false;
        }
    }
}

void sp1_hh_seq_start(sp1_hh_seq_t *seq) {
    if (seq == NULL) {
        return;
    }
    seq->pending_count = 0U;
    seq->midi_clk_count = 0U;
    seq->beat_tick_accum = 0U;
    seq->last_beat_step = 0U;
    seq->global_16th = 0U;
    seq->active_chord_bar = 0U;
    for (uint8_t t = 0U; t < SP1_HH_SEQ_NUM_TRACKS; ++t) {
        seq->tracks[t].current_step = 0U;
    }
    sp1_clock_start(&seq->clock);
}

void sp1_hh_seq_stop(sp1_hh_seq_t *seq) {
    if (seq == NULL) {
        return;
    }
    sp1_clock_stop(&seq->clock);
    seq->pending_count = 0U;
    seq->midi_clk_count = 0U;
    hh_seq_flush_midi_notes_off(seq, 0U);
}

bool sp1_hh_seq_is_running(const sp1_hh_seq_t *seq) {
    return (seq != NULL) && sp1_clock_is_running(&seq->clock);
}

void sp1_hh_seq_set_bpm_x100(sp1_hh_seq_t *seq, uint32_t bpm_x100) {
    if (seq == NULL) {
        return;
    }
    sp1_clock_set_bpm_x100(&seq->clock, bpm_x100);
}

uint32_t sp1_hh_seq_get_bpm_x100(const sp1_hh_seq_t *seq) {
    return (seq != NULL) ? sp1_clock_get_bpm_x100(&seq->clock) : 9000U;
}

uint32_t sp1_hh_seq_get_step_frames(const sp1_hh_seq_t *seq) {
    return (seq != NULL) ? sp1_clock_get_step_frames(&seq->clock) : 8000U;
}

void sp1_hh_seq_set_swing(sp1_hh_seq_t *seq, float swing_0_50_to_0_70) {
    if (seq == NULL) {
        return;
    }
    seq->swing = hh_seq_clampf(swing_0_50_to_0_70, SP1_HH_SEQ_SWING_MIN, SP1_HH_SEQ_SWING_MAX);
}

void sp1_hh_seq_set_key_root(sp1_hh_seq_t *seq, uint8_t root_midi) {
    if (seq == NULL) {
        return;
    }
    if (root_midi < 36U) { root_midi = 36U; }
    if (root_midi > 72U) { root_midi = 72U; }
    seq->key_root_midi = root_midi;
}

void sp1_hh_seq_transpose_key(sp1_hh_seq_t *seq, int8_t delta_semitones) {
    if (seq == NULL) {
        return;
    }
    int next = (int)seq->key_root_midi + (int)delta_semitones;
    if (next < 36) { next = 36; }
    if (next > 72) { next = 72; }
    seq->key_root_midi = (uint8_t)next;
}

void sp1_hh_seq_set_progression(sp1_hh_seq_t *seq, sp1_hh_progression_t prog) {
    if (seq == NULL) {
        return;
    }
    if (prog >= SP1_HH_PROG_COUNT) {
        prog = SP1_HH_PROG_DILLA_2516;
    }
    seq->progression = (uint8_t)prog;
}

void sp1_hh_seq_set_chord_rhythm(sp1_hh_seq_t *seq, sp1_hh_chord_rhythm_t rhythm) {
    if (seq == NULL) {
        return;
    }
    if (rhythm >= SP1_HH_CHORD_RHYTHM_COUNT) {
        rhythm = SP1_HH_CHORD_RHYTHM_CHOP;
    }
    seq->chord_rhythm = (uint8_t)rhythm;
    memcpy(seq->tracks[SP1_HH_TRACK_CHORD].template_vel,
           k_hh_chord_rhythms[rhythm],
           SP1_HH_SEQ_TEMPLATE_STEPS);
}

void sp1_hh_seq_get_chord_slot(const sp1_hh_seq_t *seq,
                               uint8_t bar_0_to_3,
                               uint8_t *out_root_midi,
                               sp1_hh_voicing_t *out_voicing) {
    if (seq == NULL) {
        return;
    }
    const uint8_t b = bar_0_to_3 & 3U;
    const uint8_t prog = (seq->progression < SP1_HH_PROG_COUNT) ? seq->progression : 0U;
    const sp1_hh_chord_slot_t *slot = &k_hh_progressions[prog][b];
    int root = (int)seq->key_root_midi + (int)slot->root_offset;
    while (root > 72) { root -= 12; }
    while (root < 36) { root += 12; }
    if (out_root_midi != NULL) {
        *out_root_midi = (uint8_t)root;
    }
    if (out_voicing != NULL) {
        *out_voicing = (sp1_hh_voicing_t)slot->voicing;
    }
}

void sp1_hh_seq_set_track_density(sp1_hh_seq_t *seq, uint8_t track, float density_0_to_1) {
    if (seq == NULL || track >= SP1_HH_SEQ_NUM_TRACKS) {
        return;
    }
    seq->tracks[track].density = hh_seq_clampf(density_0_to_1, 0.0f, 1.0f);
    hh_seq_rebuild_euclid(&seq->tracks[track]);
}

void sp1_hh_seq_set_track_nudge_ms(sp1_hh_seq_t *seq, uint8_t track, float nudge_ms) {
    if (seq == NULL || track >= SP1_HH_SEQ_NUM_TRACKS) {
        return;
    }
    const float clamped = hh_seq_clampf(nudge_ms, -SP1_HH_SEQ_NUDGE_MAX_MS, SP1_HH_SEQ_NUDGE_MAX_MS);
    seq->tracks[track].nudge_ms = clamped;
    seq->tracks[track].nudge_frames = (int32_t)(clamped * SP1_HH_FRAMES_PER_MS);
}

void sp1_hh_seq_set_track_ghost_prob(sp1_hh_seq_t *seq, uint8_t track, float prob_0_to_1) {
    if (seq == NULL || track >= SP1_HH_SEQ_NUM_TRACKS) {
        return;
    }
    seq->tracks[track].ghost_prob = hh_seq_clampf(prob_0_to_1, 0.0f, 1.0f);
}

void sp1_hh_seq_set_track_rotation(sp1_hh_seq_t *seq, uint8_t track, uint8_t rotation) {
    if (seq == NULL || track >= SP1_HH_SEQ_NUM_TRACKS) {
        return;
    }
    seq->tracks[track].rotation = rotation % 32U;
    hh_seq_rebuild_euclid(&seq->tracks[track]);
}

void sp1_hh_seq_set_track_steps(sp1_hh_seq_t *seq, uint8_t track, uint8_t steps) {
    if (seq == NULL || track >= SP1_HH_SEQ_NUM_TRACKS) {
        return;
    }
    if (steps < 1U) { steps = 1U; }
    if (steps > 32U) { steps = 32U; }
    seq->tracks[track].steps = steps;
    seq->tracks[track].current_step = (uint8_t)(seq->tracks[track].current_step % steps);
    hh_seq_rebuild_euclid(&seq->tracks[track]);
}

void sp1_hh_seq_set_track_muted(sp1_hh_seq_t *seq, uint8_t track, bool muted) {
    if (seq == NULL || track >= SP1_HH_SEQ_NUM_TRACKS) {
        return;
    }
    seq->tracks[track].muted = muted;
}

bool sp1_hh_seq_toggle_track_muted(sp1_hh_seq_t *seq, uint8_t track) {
    if (seq == NULL || track >= SP1_HH_SEQ_NUM_TRACKS) {
        return false;
    }
    seq->tracks[track].muted = !seq->tracks[track].muted;
    return seq->tracks[track].muted;
}

void sp1_hh_seq_set_drum_drop(sp1_hh_seq_t *seq, bool active) {
    if (seq == NULL) {
        return;
    }
    seq->drum_drop_active = active;
}

void sp1_hh_seq_trigger_manual(sp1_hh_seq_t *seq, uint8_t track, uint8_t velocity) {
    if (seq == NULL || track >= SP1_HH_SEQ_NUM_TRACKS || seq->manual_count >= 8U) {
        return;
    }
    sp1_hh_manual_trig_t *m = &seq->manual_q[seq->manual_count++];
    m->track = track;
    m->velocity = (velocity == 0U) ? SP1_HH_VEL_NORM : velocity;
    m->accent = (m->velocity >= 110U);
    if (track == SP1_HH_TRACK_CHORD) {
        uint8_t root = 48U;
        sp1_hh_voicing_t voicing = SP1_HH_VOICING_MIN9;
        sp1_hh_seq_get_chord_slot(seq, seq->active_chord_bar, &root, &voicing);
        m->midi_note = root;
        m->voicing_or_step = (uint8_t)voicing;
    } else {
        static const uint8_t gm[3] = { SP1_SEQ_GM_NOTE_KICK, SP1_SEQ_GM_NOTE_SNARE, SP1_SEQ_GM_NOTE_HAT };
        m->midi_note = gm[track];
        m->voicing_or_step = 0U;
    }
}

void sp1_hh_seq_trigger_chord_slot(sp1_hh_seq_t *seq, uint8_t bar_0_to_3, uint8_t velocity) {
    if (seq == NULL || seq->manual_count >= 8U) {
        return;
    }
    uint8_t root = 48U;
    sp1_hh_voicing_t voicing = SP1_HH_VOICING_MIN9;
    sp1_hh_seq_get_chord_slot(seq, bar_0_to_3 & 3U, &root, &voicing);
    seq->active_chord_bar = bar_0_to_3 & 3U;

    sp1_hh_manual_trig_t *m = &seq->manual_q[seq->manual_count++];
    m->track = SP1_HH_TRACK_CHORD;
    m->midi_note = root;
    m->voicing_or_step = (uint8_t)voicing;
    m->velocity = (velocity == 0U) ? SP1_HH_VEL_ACCENT : velocity;
    m->accent = true;
}

static void hh_seq_enqueue_pending(sp1_hh_seq_t *seq, const sp1_seq_trigger_event_t *ev) {
    if (seq->pending_count < SP1_HH_SEQ_PENDING_CAP) {
        seq->pending_q[seq->pending_count++] = *ev;
    }
}

static void hh_seq_emit_midi_note(sp1_hh_seq_t *seq, const sp1_seq_trigger_event_t *ev) {
    const uint8_t ch = (ev->track == SP1_HH_TRACK_CHORD) ? SP1_HH_MIDI_CHORD_CH : SP1_HH_MIDI_DRUM_CH;
    sp1_hh_midi_active_t *act = &seq->midi_active[ev->track];
    if (act->active) {
        sp1_midi_msg_t prev_off = {
            .timestamp_us = sp1_clock_frame_to_us(ev->sample_frame),
            .status = act->status_off,
            .data1 = act->note,
            .data2 = 0U,
            .length = 3U
        };
        (void)sp1_hal_midi_send(&prev_off);
    }
    sp1_midi_msg_t on = {
        .timestamp_us = sp1_clock_frame_to_us(ev->sample_frame),
        .status = (uint8_t)(0x90U | ch),
        .data1 = ev->midi_note,
        .data2 = ev->velocity,
        .length = 3U
    };
    (void)sp1_hal_midi_send(&on);
    act->active = true;
    act->status_off = (uint8_t)(0x80U | ch);
    act->note = ev->midi_note;
    act->off_frame = ev->sample_frame + SP1_HH_MIDI_GATE_FRAMES;
}

/* Determine step hit level (0=rest, 1=ghost, 2=norm, 3=accent) blending kit groove template
 * with live density thinning (< 0.50) and Bjorklund Euclidean fills (> 0.50). */
static uint8_t hh_seq_eval_step(const sp1_hh_seq_track_t *tr, uint8_t step) {
    const float d = tr->density;
    if (d < 0.03f) {
        return 0U;
    }
    const uint8_t tpl_idx = (uint8_t)((step + tr->rotation) & 15U);
    const uint8_t base = tr->template_vel[tpl_idx];

    if (d <= 0.55f) {
        if (base == 0U) {
            return 0U;
        }
        /* Thin gracefully: < 0.35 drops ghosts, < 0.18 keeps accents only */
        if (d < 0.18f && base < 3U) {
            return 0U;
        }
        if (d < 0.36f && base == 1U) {
            return 0U;
        }
        return base;
    }

    /* Density > 0.55: keep template anchor hits + add Euclidean groove fills */
    if (base > 0U) {
        return base;
    }
    if (sp1_euclid_step_active(tr->euclid.mask, step)) {
        return (d > 0.82f) ? 2U : 1U;
    }
    return 0U;
}

uint32_t sp1_hh_seq_process_block(sp1_hh_seq_t *seq,
                                  uint64_t block_start_frame,
                                  uint32_t num_frames,
                                  sp1_seq_trigger_event_t *out_triggers,
                                  uint32_t max_triggers) {
    if (seq == NULL || num_frames == 0U) {
        return 0U;
    }

    const uint64_t block_end = block_start_frame + (uint64_t)num_frames;
    uint32_t out_count = 0U;

    /* 1. Drain immediate manual pad & MIDI chord triggers at offset 0 */
    for (uint8_t i = 0U; i < seq->manual_count; ++i) {
        const sp1_hh_manual_trig_t *m = &seq->manual_q[i];
        sp1_seq_trigger_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.sample_frame = block_start_frame;
        ev.block_offset = 0U;
        ev.gate_frames = SP1_HH_MIDI_GATE_FRAMES;
        ev.track = m->track;
        ev.step_index = m->voicing_or_step;
        ev.velocity = m->velocity;
        ev.midi_note = m->midi_note;
        ev.accent = m->accent;
        if (out_triggers != NULL && out_count < max_triggers) {
            out_triggers[out_count++] = ev;
        }
        hh_seq_emit_midi_note(seq, &ev);
    }
    seq->manual_count = 0U;

    /* 2. Advance 24 PPQN master/follower clock */
    sp1_clock_event_t clk_events[16];
    const uint32_t clk_n = sp1_clock_process_block(&seq->clock,
                                                   block_start_frame,
                                                   num_frames,
                                                   clk_events,
                                                   16U);

    const uint32_t step_frames = sp1_clock_get_step_frames(&seq->clock);
    const float swing_excess = seq->swing - 0.50f; /* [0.00..0.20] */
    const uint32_t swing_delay_frames = (uint32_t)((float)step_frames * (swing_excess * 2.0f));

    for (uint32_t c = 0U; c < clk_n; ++c) {
        const sp1_clock_event_t *ce = &clk_events[c];

        if (ce->type == SP1_CLOCK_EVT_STOP) {
            seq->pending_count = 0U;
            seq->midi_clk_count = 0U;
            hh_seq_flush_midi_notes_off(seq, block_start_frame);
            continue;
        }

        if (ce->type == SP1_CLOCK_EVT_START) {
            hh_seq_flush_midi_notes_off(seq, block_start_frame);
            seq->pending_count = 0U;
            seq->midi_clk_count = 0U;
            seq->beat_tick_accum = 0U;
            seq->last_beat_step = 0U;
            seq->global_16th = 0U;
            seq->active_chord_bar = 0U;
            for (uint8_t t = 0U; t < SP1_HH_SEQ_NUM_TRACKS; ++t) {
                seq->tracks[t].current_step = 0U;
            }
            if (seq->clock.mode == SP1_CLOCK_MODE_INTERNAL &&
                seq->midi_clk_count < SP1_HH_SEQ_MIDI_CLK_CAP) {
                seq->midi_clk_q[seq->midi_clk_count].sample_frame =
                    ce->sample_frame + SP1_HH_SEQ_LOOKAHEAD_FRAMES;
                seq->midi_clk_q[seq->midi_clk_count].status = 0xFAU;
                seq->midi_clk_count++;
            }
            continue;
        }

        if (ce->type != SP1_CLOCK_EVT_TICK) {
            continue;
        }

        if (seq->clock.mode == SP1_CLOCK_MODE_INTERNAL &&
            seq->midi_clk_count < SP1_HH_SEQ_MIDI_CLK_CAP) {
            seq->midi_clk_q[seq->midi_clk_count].sample_frame =
                ce->sample_frame + SP1_HH_SEQ_LOOKAHEAD_FRAMES;
            seq->midi_clk_q[seq->midi_clk_count].status = 0xF8U;
            seq->midi_clk_count++;
        }

        if (seq->beat_tick_accum == 0U) {
            seq->last_beat_step = (ce->tick_index / SP1_HH_TICKS_PER_BEAT) & 3U;
        }
        seq->beat_tick_accum++;
        if (seq->beat_tick_accum >= SP1_HH_TICKS_PER_BEAT) {
            seq->beat_tick_accum = 0U;
        }

        /* Schedule each track on its 16th-note boundary (every 6 PPQN ticks) */
        const bool is_16th = ((ce->tick_index % SP1_HH_TICKS_PER_16TH) == 0U);
        if (!is_16th) {
            continue;
        }

        const uint32_t g16 = seq->global_16th;
        seq->active_chord_bar = (uint8_t)((g16 >> 4U) & 3U);
        seq->global_16th = g16 + 1U;

        const bool odd_16th = ((g16 & 1U) != 0U);
        const uint32_t sw_frames = odd_16th ? swing_delay_frames : 0U;

        for (uint8_t t = 0U; t < SP1_HH_SEQ_NUM_TRACKS; ++t) {
            sp1_hh_seq_track_t *tr = &seq->tracks[t];
            const uint8_t step = tr->current_step;
            tr->current_step = (uint8_t)((step + 1U) % ((tr->steps == 0U) ? 16U : tr->steps));

            const bool dropped = (seq->drum_drop_active && t < SP1_HH_TRACK_CHORD);
            if (tr->muted || dropped) {
                continue;
            }

            const uint8_t level = hh_seq_eval_step(tr, step);
            if (level == 0U) {
                continue;
            }

            /* Ghost hits & non-accents obey ghost_prob */
            if (level == 1U && hh_seq_rng_unit(seq) > tr->ghost_prob) {
                continue;
            }
            if (level == 2U && tr->ghost_prob < 0.50f &&
                hh_seq_rng_unit(seq) > (tr->ghost_prob * 2.0f)) {
                continue;
            }

            int64_t fire = (int64_t)ce->sample_frame +
                           (int64_t)SP1_HH_SEQ_LOOKAHEAD_FRAMES +
                           (int64_t)sw_frames +
                           (int64_t)tr->nudge_frames;
            if (fire < (int64_t)block_start_frame) {
                fire = (int64_t)block_start_frame;
            }

            sp1_seq_trigger_event_t ev;
            memset(&ev, 0, sizeof(ev));
            ev.sample_frame = (uint64_t)fire;
            ev.gate_frames = SP1_HH_MIDI_GATE_FRAMES;
            ev.track = t;
            ev.accent = (level == 3U);
            ev.velocity = (level == 3U) ? SP1_HH_VEL_ACCENT
                                        : ((level == 2U) ? SP1_HH_VEL_NORM : SP1_HH_VEL_GHOST);

            if (t == SP1_HH_TRACK_CHORD) {
                uint8_t root = 48U;
                sp1_hh_voicing_t voicing = SP1_HH_VOICING_MIN9;
                sp1_hh_seq_get_chord_slot(seq, seq->active_chord_bar, &root, &voicing);
                ev.midi_note = root;
                ev.step_index = (uint8_t)voicing;
            } else {
                static const uint8_t gm[3] = {
                    SP1_SEQ_GM_NOTE_KICK, SP1_SEQ_GM_NOTE_SNARE, SP1_SEQ_GM_NOTE_HAT
                };
                ev.midi_note = gm[t];
                ev.step_index = step;
            }

            hh_seq_enqueue_pending(seq, &ev);
        }
    }

    /* 3. Emit deferred MIDI clock messages falling inside this block */
    uint8_t clk_write = 0U;
    for (uint8_t i = 0U; i < seq->midi_clk_count; ++i) {
        if (seq->midi_clk_q[i].sample_frame < block_end) {
            sp1_midi_msg_t m = {
                .timestamp_us = sp1_clock_frame_to_us(seq->midi_clk_q[i].sample_frame),
                .status = seq->midi_clk_q[i].status,
                .data1 = 0U,
                .data2 = 0U,
                .length = 1U
            };
            (void)sp1_hal_midi_send(&m);
        } else {
            seq->midi_clk_q[clk_write++] = seq->midi_clk_q[i];
        }
    }
    seq->midi_clk_count = clk_write;

    /* 4. Emit Note Offs falling inside this block */
    for (uint8_t t = 0U; t < SP1_HH_SEQ_NUM_TRACKS; ++t) {
        if (seq->midi_active[t].active && seq->midi_active[t].off_frame < block_end) {
            sp1_midi_msg_t off = {
                .timestamp_us = sp1_clock_frame_to_us(seq->midi_active[t].off_frame),
                .status = seq->midi_active[t].status_off,
                .data1 = seq->midi_active[t].note,
                .data2 = 0U,
                .length = 3U
            };
            (void)sp1_hal_midi_send(&off);
            seq->midi_active[t].active = false;
        }
    }

    /* 5. Drain due pending triggers into out_triggers in chronological order */
    uint8_t pend_write = 0U;
    for (uint8_t i = 0U; i < seq->pending_count; ++i) {
        sp1_seq_trigger_event_t ev = seq->pending_q[i];
        if (ev.sample_frame < block_end) {
            ev.block_offset = (ev.sample_frame > block_start_frame)
                                  ? (uint32_t)(ev.sample_frame - block_start_frame)
                                  : 0U;
            if (ev.block_offset >= num_frames) {
                ev.block_offset = num_frames - 1U;
            }
            if (out_triggers != NULL && out_count < max_triggers) {
                out_triggers[out_count++] = ev;
            }
            hh_seq_emit_midi_note(seq, &ev);
        } else {
            seq->pending_q[pend_write++] = ev;
        }
    }
    seq->pending_count = pend_write;

    /* Simple insertion sort by block_offset (tiny N <= 16) */
    if (out_triggers != NULL && out_count > 1U) {
        for (uint32_t i = 1U; i < out_count; ++i) {
            sp1_seq_trigger_event_t key = out_triggers[i];
            uint32_t j = i;
            while (j > 0U && out_triggers[j - 1U].block_offset > key.block_offset) {
                out_triggers[j] = out_triggers[j - 1U];
                j--;
            }
            out_triggers[j] = key;
        }
    }

    return out_count;
}
