#include "core/dub_seq.h"

#include <stddef.h>
#include <string.h>

/* 24 PPQN ticks per step for the 5 track speeds: 0.25x, 0.5x, 1x, 1.5x, 2x */
static const uint8_t k_dub_speed_ticks[5] = { 24U, 12U, 6U, 4U, 3U };

/* Curated chord groove bitmasks on a 16-step bar */
static const uint32_t k_chord_groove_masks[4] = {
    0x0000U, /* HAND: manual only */
    0x4444U, /* SKANK: offbeat 8ths (steps 2, 6, 10, 14) */
    0x4404U, /* SPARSE: Berlin 3 hits/bar (steps 2, 10, 14) */
    0x0001U  /* ONE: single bar-1 stab left to echo */
};

/* Minor/dub pentatonic intervals for locked Sub Bass phrases */
static const int8_t k_dub_sub_intervals[6] = { 0, 0, 7, 10, 12, 3 };

/* 4 Built-in Dub Kit Groove Presets */
typedef struct {
    uint32_t bpm_x100;
    uint8_t root_midi;
    uint8_t chord_groove;
    uint8_t kick_k;
    uint8_t kick_n;
    uint8_t chord_k;
    uint8_t chord_rot;
    uint8_t perc_k;
    uint8_t perc_rot;
    float swing;
    float sub_density;
    float sub_slide;
} dub_kit_seq_preset_t;

static const dub_kit_seq_preset_t k_dub_kit_seq[SP1_DUB_SEQ_NUM_KITS] = {
    /* 0: Warm Berlin (118 BPM, C min7, SKANK, rolling sub, sparse rim) */
    { 11800U, 48U, (uint8_t)SP1_DUB_GROOVE_SKANK,  4U, 16U, 4U, 2U, 3U, 2U, 0.54f, 0.55f, 0.30f },
    /* 1: Underwater (112 BPM, F min9, SPARSE, pedal sub, airy shaker) */
    { 11200U, 53U, (uint8_t)SP1_DUB_GROOVE_SPARSE, 4U, 16U, 3U, 2U, 5U, 1U, 0.52f, 0.35f, 0.45f },
    /* 2: Tape Dubplate (122 BPM, A sus4, ONE throw, fifths sub, offbeat hat) */
    { 12200U, 57U, (uint8_t)SP1_DUB_GROOVE_ONE,    4U, 16U, 1U, 0U, 4U, 2U, 0.56f, 0.50f, 0.35f },
    /* 3: Industrial (126 BPM, D quartal, EUCLID chord pulse, dark octave sub) */
    { 12600U, 50U, (uint8_t)SP1_DUB_GROOVE_EUCLID, 4U, 16U, 5U, 3U, 7U, 1U, 0.50f, 0.65f, 0.25f }
};

static inline uint32_t dub_rng_next(uint32_t *state) {
    uint32_t x = *state;
    if (x == 0U) {
        x = 0xA3C59AC3U;
    }
    x ^= x << 13U;
    x ^= x >> 17U;
    x ^= x << 5U;
    *state = x;
    return x;
}

static inline float clampf_seq(float x, float lo, float hi) {
    if (x < lo) {
        return lo;
    }
    if (x > hi) {
        return hi;
    }
    return x;
}

static uint8_t compute_sub_note(const sp1_dub_seq_t *seq, int8_t interval) {
    uint8_t pc = seq->chord_root_midi;
    while (pc >= 12U) {
        pc = (uint8_t)(pc - 12U);
    }
    int32_t base = (seq->sub_octave == 0U) ? 24 : 36; /* C1 or C2 */
    int32_t note = base + (int32_t)pc + (int32_t)interval;
    while (note > 47) {
        note -= 12;
    }
    while (note < 24) {
        note += 12;
    }
    return (uint8_t)note;
}

static void generate_sub_phrase(sp1_dub_seq_t *seq) {
    /* Always anchor downbeat or offbeat-1 with root for solid dub foundation */
    const uint32_t thresh = (uint32_t)(clampf_seq(seq->sub_density, 0.10f, 0.95f) * 255.0f);
    const uint32_t slide_thresh = (uint32_t)(clampf_seq(seq->sub_slide_amt, 0.0f, 1.0f) * 255.0f);

    for (uint32_t i = 0U; i < SP1_DUB_SEQ_SUB_STEPS; ++i) {
        sp1_dub_sub_step_t *st = &seq->sub_phrase[i];
        const uint32_t r = dub_rng_next(&seq->rng);
        bool active = ((r & 0xFFU) < thresh);
        if (i == 0U) {
            active = true; /* Anchor step 0 */
        } else if (i == 10U && seq->sub_density >= 0.35f) {
            active = true; /* Classic dub syncopation */
        }

        uint8_t flags = active ? SP1_DUB_SUB_FLAG_ACTIVE : 0U;
        if (active && (((r >> 8U) & 0xFFU) < slide_thresh)) {
            flags |= SP1_DUB_SUB_FLAG_SLIDE;
        }
        if (active && (i == 0U || (((r >> 16U) & 0x07U) == 0U))) {
            flags |= SP1_DUB_SUB_FLAG_ACCENT;
        }

        /* Step 0 is always root (0); other steps pick from dub intervals */
        st->interval = (i == 0U) ? 0 : k_dub_sub_intervals[(r >> 20U) % 6U];
        st->flags = flags;
        st->gate_steps = (uint8_t)(1U + ((r >> 24U) & 1U)); /* 1 or 2 16ths */
        st->pad = 0U;
    }
}

/* Incoming USB-MIDI passthrough: Note On triggers live Dub Chord Stab & locks root */
static void dub_midi_rx_passthrough(const sp1_midi_msg_t *msg, void *user_ctx) {
    sp1_dub_seq_t *seq = (sp1_dub_seq_t *)user_ctx;
    if (seq == NULL || msg == NULL) {
        return;
    }
    const uint8_t status_hi = (uint8_t)(msg->status & 0xF0U);
    if (status_hi == 0x90U && msg->data2 > 0U) {
        uint8_t root = msg->data1;
        if (root < 36U) {
            root = 36U;
        } else if (root > 72U) {
            root = 72U;
        }
        seq->chord_root_midi = root;
        sp1_dub_seq_trigger_manual(seq, 1U, root, msg->data2, msg->data2 >= 110U);
    }
}

void sp1_dub_seq_init(sp1_dub_seq_t *seq) {
    if (seq == NULL) {
        return;
    }
    memset(seq, 0, sizeof(*seq));

    sp1_clock_init(&seq->clock);
    seq->clock.defer_midi_tx = true;
    sp1_clock_set_midi_passthrough(&seq->clock, dub_midi_rx_passthrough, seq);

    seq->rng = 0xD0B70123U;
    seq->sub_octave = 1U; /* C2..B2 */

    for (uint8_t t = 0U; t < SP1_DUB_SEQ_NUM_TRACKS; ++t) {
        sp1_euclid_pattern_set(&seq->tracks[t].euclid, 4U, 16U, 0U);
        seq->tracks[t].speed_idx = 2U; /* 1x = 6 ticks/step */
        seq->tracks[t].ticks_per_step = k_dub_speed_ticks[2];
        seq->tracks[t].probability = 1.0f;
        seq->tracks[t].nudge_ms = 0.0f;
        seq->tracks[t].nudge_frames = 0;
        seq->tracks[t].muted = false;
    }

    sp1_dub_seq_load_kit(seq, 0U);
}

void sp1_dub_seq_load_kit(sp1_dub_seq_t *seq, uint8_t kit_idx) {
    if (seq == NULL) {
        return;
    }
    if (kit_idx >= SP1_DUB_SEQ_NUM_KITS) {
        kit_idx = 0U;
    }
    seq->active_kit = kit_idx;
    const dub_kit_seq_preset_t *p = &k_dub_kit_seq[kit_idx];

    sp1_clock_set_bpm_x100(&seq->clock, p->bpm_x100);
    seq->chord_root_midi = p->root_midi;
    seq->chord_groove = p->chord_groove;
    seq->swing = p->swing;
    seq->sub_density = p->sub_density;
    seq->sub_slide_amt = p->sub_slide;

    sp1_euclid_pattern_set(&seq->tracks[0].euclid, p->kick_k, p->kick_n, 0U);
    sp1_euclid_pattern_set(&seq->tracks[1].euclid, p->chord_k, 16U, p->chord_rot);
    sp1_euclid_pattern_set(&seq->tracks[2].euclid, 6U, 16U, 0U);
    sp1_euclid_pattern_set(&seq->tracks[3].euclid, p->perc_k, 16U, p->perc_rot);

    /* Seed deterministic kit bassline */
    seq->rng = 0xD0B70123U ^ ((uint32_t)(kit_idx + 1U) * 0x9E3779B9U);
    seq->sub_use_euclid = false;
    generate_sub_phrase(seq);
}

void sp1_dub_seq_start(sp1_dub_seq_t *seq) {
    if (seq == NULL) {
        return;
    }
    for (uint8_t t = 0U; t < SP1_DUB_SEQ_NUM_TRACKS; ++t) {
        seq->tracks[t].tick_accum = 0U;
        seq->tracks[t].current_step = 0U;
    }
    seq->pending_count = 0U;
    seq->midi_clk_count = 0U;
    seq->last_beat_step = 0U;
    seq->beat_tick_accum = 0U;
    sp1_clock_start(&seq->clock);
}

void sp1_dub_seq_stop(sp1_dub_seq_t *seq) {
    if (seq == NULL) {
        return;
    }
    seq->pending_count = 0U;
    seq->midi_clk_count = 0U;
    for (uint8_t t = 0U; t < SP1_DUB_SEQ_NUM_TRACKS; ++t) {
        if (seq->midi_active[t].active) {
            sp1_midi_msg_t off_msg;
            off_msg.timestamp_us = sp1_clock_frame_to_us(seq->midi_active[t].off_frame);
            off_msg.status = seq->midi_active[t].status_off;
            off_msg.data1 = seq->midi_active[t].note;
            off_msg.data2 = 0U;
            (void)sp1_hal_midi_send(&off_msg);
            seq->midi_active[t].active = false;
        }
    }
    sp1_clock_stop(&seq->clock);
}

bool sp1_dub_seq_is_running(const sp1_dub_seq_t *seq) {
    if (seq == NULL) {
        return false;
    }
    return sp1_clock_is_running(&seq->clock);
}

void sp1_dub_seq_set_bpm_x100(sp1_dub_seq_t *seq, uint32_t bpm_x100) {
    if (seq == NULL) {
        return;
    }
    sp1_clock_set_bpm_x100(&seq->clock, bpm_x100);
}

uint32_t sp1_dub_seq_get_bpm_x100(const sp1_dub_seq_t *seq) {
    if (seq == NULL) {
        return 11800U;
    }
    return sp1_clock_get_bpm_x100(&seq->clock);
}

uint32_t sp1_dub_seq_get_step_frames(const sp1_dub_seq_t *seq) {
    if (seq == NULL) {
        return 6000U;
    }
    return sp1_clock_get_step_frames(&seq->clock);
}

void sp1_dub_seq_set_swing(sp1_dub_seq_t *seq, float swing_0_50_to_0_66) {
    if (seq == NULL) {
        return;
    }
    seq->swing = clampf_seq(swing_0_50_to_0_66, SP1_DUB_SEQ_SWING_MIN, SP1_DUB_SEQ_SWING_MAX);
}

void sp1_dub_seq_set_chord_root(sp1_dub_seq_t *seq, uint8_t root_midi) {
    if (seq == NULL) {
        return;
    }
    if (root_midi < 36U) {
        root_midi = 36U;
    } else if (root_midi > 72U) {
        root_midi = 72U;
    }
    seq->chord_root_midi = root_midi;
}

void sp1_dub_seq_transpose_root(sp1_dub_seq_t *seq, int8_t delta_semitones) {
    if (seq == NULL) {
        return;
    }
    int32_t next = (int32_t)seq->chord_root_midi + (int32_t)delta_semitones;
    if (next < 36) {
        next = 36;
    } else if (next > 72) {
        next = 72;
    }
    seq->chord_root_midi = (uint8_t)next;
}

void sp1_dub_seq_set_chord_groove(sp1_dub_seq_t *seq, sp1_dub_chord_groove_t groove) {
    if (seq == NULL) {
        return;
    }
    if ((uint32_t)groove >= (uint32_t)SP1_DUB_GROOVE_COUNT) {
        groove = SP1_DUB_GROOVE_SKANK;
    }
    seq->chord_groove = (uint8_t)groove;
}

void sp1_dub_seq_set_sub_octave(sp1_dub_seq_t *seq, uint8_t octave_0_or_1) {
    if (seq == NULL) {
        return;
    }
    seq->sub_octave = (octave_0_or_1 != 0U) ? 1U : 0U;
}

void sp1_dub_seq_set_sub_density(sp1_dub_seq_t *seq, float density_0_to_1) {
    if (seq == NULL) {
        return;
    }
    seq->sub_density = clampf_seq(density_0_to_1, 0.0f, 1.0f);
}

void sp1_dub_seq_set_sub_slide(sp1_dub_seq_t *seq, float slide_0_to_1) {
    if (seq == NULL) {
        return;
    }
    seq->sub_slide_amt = clampf_seq(slide_0_to_1, 0.0f, 1.0f);
}

void sp1_dub_seq_mutate_sub(sp1_dub_seq_t *seq) {
    if (seq == NULL) {
        return;
    }
    seq->sub_use_euclid = false;
    /* Mutate 3 non-downbeat steps to evolve the locked bassline organically */
    for (uint32_t k = 0U; k < 3U; ++k) {
        const uint32_t r = dub_rng_next(&seq->rng);
        const uint32_t step = 1U + (r % (SP1_DUB_SEQ_SUB_STEPS - 1U));
        sp1_dub_sub_step_t *st = &seq->sub_phrase[step];
        st->flags ^= SP1_DUB_SUB_FLAG_ACTIVE;
        if ((st->flags & SP1_DUB_SUB_FLAG_ACTIVE) != 0U) {
            st->interval = k_dub_sub_intervals[(r >> 8U) % 6U];
            if (((r >> 16U) & 3U) == 0U) {
                st->flags |= SP1_DUB_SUB_FLAG_SLIDE;
            } else {
                st->flags &= (uint8_t)~SP1_DUB_SUB_FLAG_SLIDE;
            }
        }
    }
}

void sp1_dub_seq_regen_sub(sp1_dub_seq_t *seq) {
    if (seq == NULL) {
        return;
    }
    seq->sub_use_euclid = false;
    generate_sub_phrase(seq);
}

void sp1_dub_seq_set_track_pulses(sp1_dub_seq_t *seq, uint8_t track, uint8_t pulses) {
    if (seq == NULL || track >= SP1_DUB_SEQ_NUM_TRACKS) {
        return;
    }
    sp1_euclid_pattern_set_pulses(&seq->tracks[track].euclid, pulses);
    if (track == 1U) {
        seq->chord_groove = (uint8_t)SP1_DUB_GROOVE_EUCLID;
    } else if (track == 2U) {
        seq->sub_use_euclid = true;
    }
}

void sp1_dub_seq_set_track_steps(sp1_dub_seq_t *seq, uint8_t track, uint8_t steps) {
    if (seq == NULL || track >= SP1_DUB_SEQ_NUM_TRACKS) {
        return;
    }
    sp1_euclid_pattern_set_steps(&seq->tracks[track].euclid, steps);
}

void sp1_dub_seq_set_track_rotation(sp1_dub_seq_t *seq, uint8_t track, uint8_t rotation) {
    if (seq == NULL || track >= SP1_DUB_SEQ_NUM_TRACKS) {
        return;
    }
    sp1_euclid_pattern_set_rotation(&seq->tracks[track].euclid, rotation);
    if (track == 2U) {
        seq->sub_use_euclid = true;
    }
}

void sp1_dub_seq_set_track_speed(sp1_dub_seq_t *seq, uint8_t track, uint8_t speed_idx_0_to_4) {
    if (seq == NULL || track >= SP1_DUB_SEQ_NUM_TRACKS) {
        return;
    }
    if (speed_idx_0_to_4 > 4U) {
        speed_idx_0_to_4 = 4U;
    }
    seq->tracks[track].speed_idx = speed_idx_0_to_4;
    seq->tracks[track].ticks_per_step = k_dub_speed_ticks[speed_idx_0_to_4];
}

void sp1_dub_seq_set_track_nudge_ms(sp1_dub_seq_t *seq, uint8_t track, float nudge_ms) {
    if (seq == NULL || track >= SP1_DUB_SEQ_NUM_TRACKS) {
        return;
    }
    const float clamped = clampf_seq(nudge_ms, -SP1_DUB_SEQ_NUDGE_MAX_MS, SP1_DUB_SEQ_NUDGE_MAX_MS);
    seq->tracks[track].nudge_ms = clamped;
    seq->tracks[track].nudge_frames = (int32_t)(clamped * 48.0f);
}

void sp1_dub_seq_set_track_prob(sp1_dub_seq_t *seq, uint8_t track, float prob_0_to_1) {
    if (seq == NULL || track >= SP1_DUB_SEQ_NUM_TRACKS) {
        return;
    }
    seq->tracks[track].probability = clampf_seq(prob_0_to_1, 0.0f, 1.0f);
}

void sp1_dub_seq_set_track_mute(sp1_dub_seq_t *seq, uint8_t track, bool muted) {
    if (seq == NULL || track >= SP1_DUB_SEQ_NUM_TRACKS) {
        return;
    }
    seq->tracks[track].muted = muted;
}

void sp1_dub_seq_toggle_track_mute(sp1_dub_seq_t *seq, uint8_t track) {
    if (seq == NULL || track >= SP1_DUB_SEQ_NUM_TRACKS) {
        return;
    }
    seq->tracks[track].muted = !seq->tracks[track].muted;
}

void sp1_dub_seq_trigger_manual(sp1_dub_seq_t *seq,
                                uint8_t track,
                                uint8_t midi_note,
                                uint8_t velocity,
                                bool accent) {
    if (seq == NULL || track >= SP1_DUB_SEQ_NUM_TRACKS || seq->manual_count >= 8U) {
        return;
    }
    sp1_dub_manual_trig_t *m = &seq->manual_q[seq->manual_count++];
    m->track = track;
    m->midi_note = (midi_note > 0U) ? midi_note : seq->chord_root_midi;
    m->velocity = (velocity > 0U) ? velocity : 112U;
    m->flags = accent ? SP1_DUB_SUB_FLAG_ACCENT : 0U;
    m->gate_frames = 6000U;
}

static void emit_midi_note_off_if_active(sp1_dub_seq_t *seq, uint8_t track, uint64_t frame) {
    if (track >= SP1_DUB_SEQ_NUM_TRACKS || !seq->midi_active[track].active) {
        return;
    }
    sp1_midi_msg_t off_msg;
    off_msg.timestamp_us = sp1_clock_frame_to_us(frame);
    off_msg.status = seq->midi_active[track].status_off;
    off_msg.data1 = seq->midi_active[track].note;
    off_msg.data2 = 0U;
    (void)sp1_hal_midi_send(&off_msg);
    seq->midi_active[track].active = false;
}

static void emit_midi_note_out(sp1_dub_seq_t *seq,
                               uint8_t track,
                               uint8_t note,
                               uint8_t velocity,
                               uint32_t gate_frames,
                               uint64_t frame) {
    if (track >= SP1_DUB_SEQ_NUM_TRACKS) {
        return;
    }
    emit_midi_note_off_if_active(seq, track, frame);

    sp1_midi_msg_t msg;
    msg.timestamp_us = sp1_clock_frame_to_us(frame);
    uint8_t ch;
    uint8_t out_note;
    uint32_t midi_gate = (gate_frames >= 96U) ? gate_frames : 2400U;
    if (track == 0U) {
        ch = 0U; /* Ch 1: Kick */
        out_note = 36U;
        if (midi_gate > 2400U) {
            midi_gate = 2400U;
        }
    } else if (track == 1U) {
        ch = 1U; /* Ch 2: Chord Stab root */
        out_note = note;
    } else if (track == 2U) {
        ch = 2U; /* Ch 3: Sub Bass */
        out_note = note;
    } else {
        ch = 0U; /* Ch 1: Rim / Hat Perc */
        out_note = 37U;
        if (midi_gate > 2400U) {
            midi_gate = 2400U;
        }
    }
    msg.status = (uint8_t)(0x90U | ch);
    msg.data1 = out_note;
    msg.data2 = velocity;
    (void)sp1_hal_midi_send(&msg);

    seq->midi_active[track].off_frame = frame + (uint64_t)midi_gate;
    seq->midi_active[track].status_off = (uint8_t)(0x80U | ch);
    seq->midi_active[track].note = out_note;
    seq->midi_active[track].active = true;
}

static void push_trigger(sp1_seq_trigger_event_t *out_triggers,
                         uint32_t *count,
                         uint32_t max_triggers,
                         uint64_t sample_frame,
                         uint32_t block_offset,
                         uint32_t gate_frames,
                         uint8_t track,
                         uint8_t step_index,
                         uint8_t velocity,
                         uint8_t midi_note,
                         bool accent,
                         bool slide) {
    if (out_triggers == NULL || *count >= max_triggers) {
        return;
    }
    sp1_seq_trigger_event_t *ev = &out_triggers[(*count)++];
    ev->sample_frame = sample_frame;
    ev->block_offset = block_offset;
    ev->gate_frames = gate_frames;
    ev->track = track;
    ev->step_index = step_index;
    ev->velocity = velocity;
    ev->midi_note = midi_note;
    ev->accent = accent;
    ev->slide = slide;
}

static void flush_all_midi_notes_off(sp1_dub_seq_t *seq, uint64_t frame) {
    for (uint8_t t = 0U; t < SP1_DUB_SEQ_NUM_TRACKS; ++t) {
        emit_midi_note_off_if_active(seq, t, frame);
    }
}

static void enqueue_midi_clk_tx(sp1_dub_seq_t *seq, uint64_t sample_frame, uint8_t status) {
    if (status == 0U || seq->midi_clk_count >= SP1_DUB_SEQ_MIDI_CLK_CAP) {
        return;
    }
    sp1_dub_midi_clk_evt_t *ev = &seq->midi_clk_q[seq->midi_clk_count++];
    ev->sample_frame = sample_frame;
    ev->status = status;
}

static void drain_midi_clk_tx(sp1_dub_seq_t *seq, uint64_t block_end_frame) {
    uint8_t write_idx = 0U;
    for (uint8_t i = 0U; i < seq->midi_clk_count; ++i) {
        const sp1_dub_midi_clk_evt_t *ev = &seq->midi_clk_q[i];
        if (ev->sample_frame < block_end_frame) {
            sp1_midi_msg_t msg;
            msg.timestamp_us = sp1_clock_frame_to_us(ev->sample_frame);
            msg.status = ev->status;
            msg.data1 = 0U;
            msg.data2 = 0U;
            (void)sp1_hal_midi_send(&msg);
        } else {
            if (write_idx != i) {
                seq->midi_clk_q[write_idx] = seq->midi_clk_q[i];
            }
            write_idx++;
        }
    }
    seq->midi_clk_count = write_idx;
}

static void enqueue_pending_trigger(sp1_dub_seq_t *seq,
                                    uint64_t target_frame,
                                    uint32_t gate_frames,
                                    uint8_t track,
                                    uint8_t step_index,
                                    uint8_t velocity,
                                    uint8_t midi_note,
                                    bool accent,
                                    bool slide) {
    if (seq->pending_count >= SP1_DUB_SEQ_PENDING_CAP) {
        return;
    }
    sp1_seq_trigger_event_t *ev = &seq->pending_q[seq->pending_count++];
    ev->sample_frame = target_frame;
    ev->block_offset = 0U;
    ev->gate_frames = gate_frames;
    ev->track = track;
    ev->step_index = step_index;
    ev->velocity = velocity;
    ev->midi_note = midi_note;
    ev->accent = accent;
    ev->slide = slide;
}

uint32_t sp1_dub_seq_process_block(sp1_dub_seq_t *seq,
                                   uint64_t block_start_frame,
                                   uint32_t num_frames,
                                   sp1_seq_trigger_event_t *out_triggers,
                                   uint32_t max_triggers) {
    if (seq == NULL || num_frames == 0U) {
        return 0U;
    }

    uint32_t out_count = 0U;
    const uint64_t block_end_frame = block_start_frame + (uint64_t)num_frames;

    /* 0. Emit any scheduled USB-MIDI Note Offs due in this block */
    for (uint8_t t = 0U; t < SP1_DUB_SEQ_NUM_TRACKS; ++t) {
        if (seq->midi_active[t].active && seq->midi_active[t].off_frame < block_end_frame) {
            emit_midi_note_off_if_active(seq, t, seq->midi_active[t].off_frame);
        }
    }

    /* 1. Drain any pending manual pad / incoming MIDI audition triggers */
    for (uint8_t i = 0U; i < seq->manual_count; ++i) {
        const sp1_dub_manual_trig_t *m = &seq->manual_q[i];
        push_trigger(out_triggers, &out_count, max_triggers,
                     block_start_frame, 0U, m->gate_frames,
                     m->track, 0U, m->velocity, m->midi_note,
                     (m->flags & SP1_DUB_SUB_FLAG_ACCENT) != 0U,
                     (m->flags & SP1_DUB_SUB_FLAG_SLIDE) != 0U);
    }
    seq->manual_count = 0U;

    /* 2. Drain any microtimed (swung / Dilla-nudged / lookahead) triggers due in this block */
    uint8_t write_idx = 0U;
    for (uint8_t i = 0U; i < seq->pending_count; ++i) {
        const sp1_seq_trigger_event_t *p = &seq->pending_q[i];
        if (p->sample_frame < block_end_frame) {
            uint32_t offset = 0U;
            if (p->sample_frame >= block_start_frame) {
                offset = (uint32_t)(p->sample_frame - block_start_frame);
            }
            push_trigger(out_triggers, &out_count, max_triggers,
                         p->sample_frame, offset, p->gate_frames,
                         p->track, p->step_index, p->velocity, p->midi_note,
                         p->accent, p->slide);
        } else {
            if (write_idx != i) {
                seq->pending_q[write_idx] = seq->pending_q[i];
            }
            write_idx++;
        }
    }
    seq->pending_count = write_idx;

    /* 3. Advance 24 PPQN clock with constant 35 ms lookahead so negative Dilla nudge
     *    [-35..0 ms] genuinely pulls notes ahead of the straight grid. */
    const uint64_t lookahead_start = block_start_frame + (uint64_t)SP1_DUB_SEQ_LOOKAHEAD_FRAMES;
    sp1_clock_event_t clk_events[SP1_CLOCK_MAX_BLOCK_EVENTS];
    const uint32_t num_clk = sp1_clock_process_block(
        &seq->clock, lookahead_start, num_frames, clk_events, SP1_CLOCK_MAX_BLOCK_EVENTS);

    const uint32_t step_frames = sp1_clock_get_step_frames(&seq->clock);

    for (uint32_t e = 0U; e < num_clk; ++e) {
        if (clk_events[e].type == SP1_CLOCK_EVT_STOP) {
            seq->pending_count = 0U;
            seq->midi_clk_count = 0U;
            out_count = 0U;
            flush_all_midi_notes_off(seq, block_start_frame);
            continue;
        }
        if (clk_events[e].type == SP1_CLOCK_EVT_START) {
            flush_all_midi_notes_off(seq, block_start_frame);
            for (uint8_t t = 0U; t < SP1_DUB_SEQ_NUM_TRACKS; ++t) {
                seq->tracks[t].tick_accum = 0U;
                seq->tracks[t].current_step = 0U;
            }
            seq->pending_count = 0U;
            seq->midi_clk_count = 0U;
            seq->last_beat_step = 0U;
            seq->beat_tick_accum = 0U;
            if (clk_events[e].midi_tx_status != 0U) {
                enqueue_midi_clk_tx(seq, clk_events[e].sample_frame, clk_events[e].midi_tx_status);
            }
            continue;
        }
        if (clk_events[e].type != SP1_CLOCK_EVT_TICK) {
            continue;
        }
        if (clk_events[e].midi_tx_status != 0U) {
            enqueue_midi_clk_tx(seq, clk_events[e].sample_frame, clk_events[e].midi_tx_status);
        }

        /* Exact division-free quarter-note beat index [0..3] for Side LED chaser */
        if (clk_events[e].tick_index == 0U) {
            seq->last_beat_step = 0U;
            seq->beat_tick_accum = 1U;
        } else {
            if (seq->beat_tick_accum >= SP1_CLOCK_PPQN) {
                seq->beat_tick_accum = 0U;
                seq->last_beat_step = (seq->last_beat_step + 1U) & 3U;
            }
            seq->beat_tick_accum++;
        }

        const uint64_t tick_frame = clk_events[e].sample_frame;

        for (uint8_t t = 0U; t < SP1_DUB_SEQ_NUM_TRACKS; ++t) {
            sp1_dub_seq_track_t *tr = &seq->tracks[t];
            if (tr->tick_accum == 0U) {
                const uint8_t step = tr->current_step;

                /* Evaluate if this track fires on this step */
                bool fire = false;
                uint8_t midi_note = seq->chord_root_midi;
                uint8_t vel = 104U;
                bool accent = (step == 0U);
                bool slide = false;
                uint32_t gate_frames = step_frames;

                if (!tr->muted) {
                    if (t == 1U) {
                        /* Chord Track: Groove pattern or Euclidean */
                        if (seq->chord_groove == (uint8_t)SP1_DUB_GROOVE_EUCLID) {
                            fire = sp1_euclid_step_active(tr->euclid.mask, step);
                        } else {
                            const uint32_t gmask = k_chord_groove_masks[seq->chord_groove];
                            fire = (((gmask >> (step & 15U)) & 1U) != 0U);
                        }
                        midi_note = seq->chord_root_midi;
                        vel = accent ? 118U : 102U;
                    } else if (t == 2U) {
                        /* Sub Track: Locked 16-step phrase, or Euclidean-modulated once edited in Mode 3 */
                        const sp1_dub_sub_step_t *sst = &seq->sub_phrase[step & 15U];
                        fire = seq->sub_use_euclid
                            ? sp1_euclid_step_active(tr->euclid.mask, step)
                            : ((sst->flags & SP1_DUB_SUB_FLAG_ACTIVE) != 0U);
                        if (fire) {
                            midi_note = compute_sub_note(seq, sst->interval);
                            accent = ((sst->flags & SP1_DUB_SUB_FLAG_ACCENT) != 0U);
                            slide = ((sst->flags & SP1_DUB_SUB_FLAG_SLIDE) != 0U);
                            vel = accent ? 120U : 100U;
                            gate_frames = step_frames * (uint32_t)sst->gate_steps;
                        }
                    } else {
                        /* Track 0 (Kick) and Track 3 (Perc): Bjorklund Euclidean */
                        fire = sp1_euclid_step_active(tr->euclid.mask, step);
                        midi_note = (t == 0U) ? 36U : 37U;
                        vel = accent ? 120U : 100U;
                    }

                    /* Per-track probability gate (exact 0% silence, 100% deterministic) */
                    if (fire && tr->probability < 0.995f) {
                        if (tr->probability <= 0.001f) {
                            fire = false;
                        } else {
                            const uint32_t r = dub_rng_next(&seq->rng) & 0xFFU;
                            const uint32_t p_thresh = (uint32_t)(tr->probability * 256.0f);
                            if (r >= p_thresh) {
                                fire = false;
                            }
                        }
                    }
                }

                if (fire) {
                    /* Compute exact target sample frame with true MPC 2:1 triplet swing
                     * (50% = straight, 66.7% = 2:1 triplet on odd 16ths) + Dilla nudge */
                    int64_t delta_frames = (int64_t)tr->nudge_frames;
                    if ((step & 1U) != 0U && seq->swing > 0.501f) {
                        delta_frames += (int64_t)((seq->swing - 0.50f) * (2.0f * (float)step_frames));
                    }
                    int64_t target_i64 = (int64_t)tick_frame + delta_frames;
                    if (target_i64 < (int64_t)block_start_frame) {
                        target_i64 = (int64_t)block_start_frame;
                    }
                    const uint64_t target_frame = (uint64_t)target_i64;

                    if (target_frame < block_end_frame) {
                        const uint32_t offset = (uint32_t)(target_frame - block_start_frame);
                        push_trigger(out_triggers, &out_count, max_triggers,
                                     target_frame, offset, gate_frames,
                                     t, step, vel, midi_note, accent, slide);
                    } else {
                        enqueue_pending_trigger(seq, target_frame, gate_frames,
                                                t, step, vel, midi_note, accent, slide);
                    }
                }

                tr->current_step = sp1_euclid_next_step(tr->current_step, tr->euclid.steps);
            }

            tr->tick_accum++;
            if (tr->tick_accum >= tr->ticks_per_step) {
                tr->tick_accum = 0U;
            }
        }
    }

    /* 4. Emit deferred outgoing USB-MIDI Start (0xFA) / Clock (0xF8) due in this block
     *    so external gear stays phase-locked to the straight audio grid. */
    drain_midi_clk_tx(seq, block_end_frame);

    /* 5. Insertion-sort out_triggers by block_offset (required by segment renderer)
     *    and emit outgoing USB-MIDI Note On in monotonic timestamp order. */
    if (out_triggers != NULL) {
        for (uint32_t i = 1U; i < out_count; ++i) {
            const sp1_seq_trigger_event_t key = out_triggers[i];
            uint32_t j = i;
            while (j > 0U && out_triggers[j - 1U].block_offset > key.block_offset) {
                out_triggers[j] = out_triggers[j - 1U];
                j--;
            }
            out_triggers[j] = key;
        }
        for (uint32_t i = 0U; i < out_count; ++i) {
            emit_midi_note_out(seq,
                               out_triggers[i].track,
                               out_triggers[i].midi_note,
                               out_triggers[i].velocity,
                               out_triggers[i].gate_frames,
                               out_triggers[i].sample_frame);
        }
    }

    return out_count;
}
