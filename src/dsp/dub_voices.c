#include "dsp/dub_voices.h"

#include <stddef.h>
#include <string.h>

/* Semitone intervals for the 6 Dub Chord voicings (Flash .rodata) */
static const uint8_t k_dub_voicing_offsets[SP1_DUB_VOICING_COUNT][SP1_DUB_CHORD_NOTES] = {
    { 0U, 3U,  7U, 10U },   /* Minor 7 */
    { 0U, 3U,  7U, 14U },   /* Minor 9 */
    { 0U, 5U,  7U, 12U },   /* Sus4 */
    { 0U, 5U, 10U, 15U },   /* Quartal */
    { 0U, 3U,  6U,  9U },   /* Dim7 */
    { 0U, 3U, 10U, 17U }    /* Minor 11 (4-note spread) */
};

/* Subtle stereo detune multipliers across the 4 chord tones for wide dub space */
static const float k_chord_detune[SP1_DUB_CHORD_NOTES] = {
    0.9975f,
    1.0022f,
    0.9988f,
    1.0031f
};

/* 4-oscillator inharmonic metallic ratios for dub hi-hat morph */
static const float k_dub_hat_base_hz[SP1_DUB_PERC_HAT_OSCS] = {
    296.0f, 415.0f, 543.0f, 811.0f
};

/* MIDI note 24 (C1) .. 87 (D#6) frequency LUT in Hz (Flash .rodata, zero powf per sample) */
static const float k_dub_midi_hz_24_87[64] = {
    32.7032f,  34.6478f,  36.7081f,  38.8909f,  41.2034f,  43.6535f,  46.2493f,  48.9994f,
    51.9131f,  55.0000f,  58.2705f,  61.7354f,  65.4064f,  69.2957f,  73.4162f,  77.7817f,
    82.4069f,  87.3071f,  92.4986f,  97.9989f, 103.8262f, 110.0000f, 116.5409f, 123.4708f,
   130.8128f, 138.5913f, 146.8324f, 155.5635f, 164.8138f, 174.6141f, 184.9972f, 195.9977f,
   207.6523f, 220.0000f, 233.0819f, 246.9417f, 261.6256f, 277.1826f, 293.6648f, 311.1270f,
   329.6276f, 349.2282f, 369.9944f, 391.9954f, 415.3047f, 440.0000f, 466.1638f, 493.8833f,
   523.2511f, 554.3653f, 587.3295f, 622.2540f, 659.2551f, 698.4565f, 739.9888f, 783.9909f,
   830.6094f, 880.0000f, 932.3275f, 987.7666f,1046.5023f,1108.7305f,1174.6591f,1244.5079f
};

/* 4 Built-in Dub Kits: [kit][track][param p0..p3] */
static const float k_dub_kit_params[SP1_DUB_NUM_KITS][SP1_DUB_NUM_TRACKS][SP1_DUB_NUM_VOICE_PARAMS] = {
    /* Kit 0: Warm Berlin */
    {
        { 0.35f, 0.55f, 0.38f, 0.30f }, /* Kick: warm deep 48 Hz thump */
        { 0.38f, 0.45f, 0.48f, 0.10f }, /* Chord: VA Saw Stack, warm dark stab */
        { 0.28f, 0.55f, 0.25f, 0.55f }, /* Sub: round sine + gentle saturation */
        { 0.48f, 0.15f, 0.32f, 0.55f }  /* Perc: woody rimshot */
    },
    /* Kit 1: Underwater */
    {
        { 0.25f, 0.65f, 0.22f, 0.18f }, /* Kick: muted subby thump */
        { 0.30f, 0.60f, 0.58f, 0.62f }, /* Chord: Organ / Sine Stack, cavernous */
        { 0.18f, 0.72f, 0.42f, 0.48f }, /* Sub: deep pedal sub */
        { 0.40f, 0.85f, 0.42f, 0.40f }  /* Perc: airy filtered shaker */
    },
    /* Kit 2: Tape Dubplate */
    {
        { 0.45f, 0.48f, 0.55f, 0.48f }, /* Kick: punchy dub kick */
        { 0.44f, 0.50f, 0.52f, 0.88f }, /* Chord: Wavefold Warm */
        { 0.45f, 0.50f, 0.35f, 0.62f }, /* Sub: warm overtone fifths */
        { 0.52f, 0.48f, 0.30f, 0.65f }  /* Perc: crisp dub offbeat hat */
    },
    /* Kit 3: Industrial */
    {
        { 0.52f, 0.42f, 0.78f, 0.78f }, /* Kick: driven Basic Channel punch */
        { 0.50f, 0.35f, 0.65f, 0.35f }, /* Chord: 2-Op FM Glass */
        { 0.65f, 0.44f, 0.20f, 0.70f }, /* Sub: driven dark octave sub */
        { 0.62f, 0.55f, 0.25f, 0.75f }  /* Perc: crisp metallic hat */
    }
};

static const uint8_t k_dub_kit_voicing[SP1_DUB_NUM_KITS] = {
    (uint8_t)SP1_DUB_VOICING_MIN7,
    (uint8_t)SP1_DUB_VOICING_MIN9,
    (uint8_t)SP1_DUB_VOICING_SUS4,
    (uint8_t)SP1_DUB_VOICING_QUARTAL
};

static const float k_dub_kit_surface[SP1_DUB_NUM_KITS] = {
    0.22f, 0.30f, 0.55f, 0.18f
};

static inline float clamp01_v(float x) {
    if (x < 0.0f) {
        return 0.0f;
    }
    if (x > 1.0f) {
        return 1.0f;
    }
    return x;
}

static inline float midi_to_hz_dub(uint8_t midi_note) {
    if (midi_note < 24U) {
        midi_note = 24U;
    } else if (midi_note > 87U) {
        midi_note = 87U;
    }
    return k_dub_midi_hz_24_87[midi_note - 24U];
}

/* Control-rate 1-pole LPF alpha: 1 - exp(-2*pi*fc/fs) approximated cleanly */
static inline float onepole_g_48k(float cutoff_hz) {
    float x = cutoff_hz * 6.2831853f * SP1_DSP_INV_FS_HZ;
    if (x < 0.001f) {
        x = 0.001f;
    }
    if (x > 0.85f) {
        x = 0.85f;
    }
    return x / (1.0f + x);
}

static void update_kick_coeffs(sp1_dub_kick_t *k, float bpm) {
    k->base_freq_hz = 36.0f + (34.0f * k->tune_param); /* 36..70 Hz */
    const float decay_sec = 0.080f + (0.370f * k->decay_param); /* 80..450 ms */
    k->amp_decay_coeff = expf(-4.5f / (decay_sec * SP1_DSP_FS_HZ));
    k->pitch_decay_coeff = expf(-1.0f / ((0.016f + (0.022f * k->punch_param)) * SP1_DSP_FS_HZ));
    k->click_decay_coeff = expf(-1.0f / (0.0028f * SP1_DSP_FS_HZ));
    k->pitch_span_hz = 70.0f + (150.0f * k->punch_param);

    /* Gentle 1-pole LP for Berlin thump (180 Hz) up to driven punch (2400 Hz) */
    const float lp_hz = 180.0f + (2220.0f * k->punch_param * k->punch_param);
    k->lp_g = onepole_g_48k(lp_hz);

    /* Tempo-scaled side-chain ducking release: ~120..320 ms */
    if (bpm < 60.0f) {
        bpm = 60.0f;
    }
    if (bpm > 180.0f) {
        bpm = 180.0f;
    }
    float beat_sec = 60.0f / bpm;
    float duck_sec = beat_sec * 0.42f;
    if (duck_sec < 0.120f) {
        duck_sec = 0.120f;
    }
    if (duck_sec > 0.320f) {
        duck_sec = 0.320f;
    }
    k->duck_release_coeff = expf(-3.5f / (duck_sec * SP1_DSP_FS_HZ));
}

static void update_chord_coeffs(sp1_dub_chord_t *c) {
    const float decay_sec = 0.055f + (0.745f * c->decay_param * c->decay_param); /* 55..800 ms */
    c->amp_decay_coeff = expf(-4.5f / (decay_sec * SP1_DSP_FS_HZ));
    c->filter_decay_coeff = expf(-5.5f / ((0.035f + (0.45f * c->decay_param)) * SP1_DSP_FS_HZ));

    uint32_t eng = (uint32_t)(c->engine_param * (float)SP1_DUB_ENGINE_COUNT);
    if (eng >= SP1_DUB_ENGINE_COUNT) {
        eng = SP1_DUB_ENGINE_COUNT - 1U;
    }
    c->engine = (uint8_t)eng;
}

static void update_chord_pitches(sp1_dub_chord_t *c) {
    uint8_t notes[SP1_DUB_CHORD_NOTES];
    sp1_dub_voices_get_chord_notes(c->root_midi,
                                   (sp1_dub_voicing_t)c->voicing,
                                   c->inversion,
                                   notes);
    for (uint32_t i = 0U; i < SP1_DUB_CHORD_NOTES; ++i) {
        const float hz = midi_to_hz_dub(notes[i]) * k_chord_detune[i];
        c->phase_inc[i] = sp1_hz_to_phase_inc(hz);
        /* FM Glass modulator ratio: 2.0x on notes 0/2, 3.0x on notes 1/3 */
        const float ratio = ((i & 1U) == 0U) ? 2.0f : 3.0f;
        c->mod_inc[i] = sp1_hz_to_phase_inc(hz * ratio);
    }
}

static void update_sub_coeffs(sp1_dub_sub_t *s) {
    const float decay_sec = 0.080f + (0.720f * s->decay_param); /* 80..800 ms */
    s->amp_decay_coeff = expf(-4.0f / (decay_sec * SP1_DSP_FS_HZ));
    const float slide_sec = 0.008f + (0.140f * s->slide_param); /* 8..148 ms */
    s->slide_coeff = 1.0f - expf(-1.0f / (slide_sec * SP1_DSP_FS_HZ));
}

static void update_perc_coeffs(sp1_dub_perc_t *p) {
    const float pitch_scale = 0.60f + (1.10f * p->pitch_param);
    for (uint32_t i = 0U; i < SP1_DUB_PERC_HAT_OSCS; ++i) {
        p->inc_hat[i] = sp1_hz_to_phase_inc(k_dub_hat_base_hz[i] * pitch_scale);
    }
    const float decay_sec = 0.020f + (0.280f * p->decay_param * p->decay_param); /* 20..300 ms */
    p->amp_decay_coeff = expf(-4.5f / (decay_sec * SP1_DSP_FS_HZ));
    p->rim_decay_coeff = expf(-4.5f / ((0.015f + (0.045f * p->decay_param)) * SP1_DSP_FS_HZ));

    const float cutoff_hz = 800.0f + (9200.0f * p->cutoff_param * p->cutoff_param);
    const float q = 1.2f + (2.5f * (1.0f - fabsf((p->morph_param * 2.0f) - 1.0f)));
    sp1_svf_set_params(&p->svf, cutoff_hz, q);
}

static void apply_strip_tone_state(uint8_t tone_mode, float tone_g, float *tone_z, float *sample) {
    if (tone_mode == 0U) {
        return;
    }
    *tone_z += tone_g * (*sample - *tone_z);
    if (fabsf(*tone_z) < SP1_DSP_DENORMAL_FLOOR) {
        *tone_z = 0.0f;
    }
    if (tone_mode == 1U) {
        *sample = *tone_z;           /* LP */
    } else {
        *sample = *sample - *tone_z; /* HP */
    }
}

static void apply_strip_tone(sp1_track_strip_t *st, float *sample) {
    apply_strip_tone_state(st->tone_mode, st->tone_g, &st->tone_z, sample);
}

void sp1_dub_voices_get_chord_notes(uint8_t root_midi,
                                    sp1_dub_voicing_t voicing,
                                    uint8_t inversion,
                                    uint8_t out_notes[SP1_DUB_CHORD_NOTES]) {
    if (out_notes == NULL) {
        return;
    }
    if ((uint32_t)voicing >= (uint32_t)SP1_DUB_VOICING_COUNT) {
        voicing = SP1_DUB_VOICING_MIN7;
    }
    if (root_midi < 36U) {
        root_midi = 36U;
    } else if (root_midi > 72U) {
        root_midi = 72U;
    }
    inversion &= 3U;

    for (uint32_t i = 0U; i < SP1_DUB_CHORD_NOTES; ++i) {
        uint32_t note = (uint32_t)root_midi + (uint32_t)k_dub_voicing_offsets[voicing][i];
        if (i < inversion) {
            note += 12U;
        }
        if (note > 87U) {
            note -= 12U;
        }
        out_notes[i] = (uint8_t)note;
    }
}

void sp1_dub_voices_init(sp1_dub_synth_t *synth) {
    if (synth == NULL) {
        return;
    }
    memset(synth, 0, sizeof(*synth));

    synth->bpm = 118.0f;
    synth->chord.root_midi = 48U; /* C3 */
    synth->sub.current_freq_hz = midi_to_hz_dub(36U); /* C2 */
    synth->sub.target_freq_hz = synth->sub.current_freq_hz;
    synth->perc.rng = 0x51A7F321U;
    synth->surface.rng = 0xD0B7EC49U;

    /* Default dub channel strips: Kick dry, Chord & Perc generously sent to 4-line delay */
    sp1_dub_voices_set_track_mix(synth, SP1_DUB_TRACK_KICK,  0.90f, 0.50f, 0.04f, 0.50f);
    sp1_dub_voices_set_track_mix(synth, SP1_DUB_TRACK_CHORD, 0.82f, 0.50f, 0.58f, 0.50f);
    sp1_dub_voices_set_track_mix(synth, SP1_DUB_TRACK_SUB,   0.85f, 0.50f, 0.00f, 0.50f);
    sp1_dub_voices_set_track_mix(synth, SP1_DUB_TRACK_PERC,  0.76f, 0.54f, 0.45f, 0.50f);

    sp1_dub_voices_load_kit(synth, 0U);
}

void sp1_dub_voices_load_kit(sp1_dub_synth_t *synth, uint8_t kit_idx) {
    if (synth == NULL) {
        return;
    }
    if (kit_idx >= SP1_DUB_NUM_KITS) {
        kit_idx = 0U;
    }
    for (uint8_t t = 0U; t < SP1_DUB_NUM_TRACKS; ++t) {
        for (uint8_t p = 0U; p < SP1_DUB_NUM_VOICE_PARAMS; ++p) {
            sp1_dub_voices_set_voice_param(synth, t, p, k_dub_kit_params[kit_idx][t][p]);
        }
    }
    sp1_dub_voices_set_chord_voicing(synth, (sp1_dub_voicing_t)k_dub_kit_voicing[kit_idx]);
    sp1_dub_voices_set_surface(synth, k_dub_kit_surface[kit_idx]);
}

void sp1_dub_voices_set_bpm(sp1_dub_synth_t *synth, float bpm) {
    if (synth == NULL) {
        return;
    }
    if (bpm < 60.0f) {
        bpm = 60.0f;
    } else if (bpm > 180.0f) {
        bpm = 180.0f;
    }
    synth->bpm = bpm;
    update_kick_coeffs(&synth->kick, synth->bpm);
}

void sp1_dub_voices_trigger_kick(sp1_dub_synth_t *synth, uint8_t velocity, bool accent) {
    if (synth == NULL) {
        return;
    }
    sp1_dub_kick_t *k = &synth->kick;
    k->phase = 0U;
    k->amp_env = 1.0f;
    k->pitch_env = 1.0f;
    k->click_env = 1.0f;
    const float target_duck = accent ? 1.0f : 0.85f;
    if (target_duck > k->duck_target) {
        k->duck_target = target_duck;
    }
    float vel = (float)velocity * SP1_DSP_INV_127;
    if (vel < 0.15f) {
        vel = 0.15f;
    }
    k->velocity_gain = vel * (accent ? 1.18f : 1.0f);
    k->active = true;
}

void sp1_dub_voices_trigger_chord(sp1_dub_synth_t *synth,
                                  uint8_t root_midi,
                                  uint8_t velocity,
                                  bool accent) {
    if (synth == NULL) {
        return;
    }
    sp1_dub_chord_t *c = &synth->chord;
    c->root_midi = root_midi;
    update_chord_pitches(c);

    /* Smooth attack from current amp_env to avoid clicks on retrigger while ringing */
    c->in_attack = true;
    c->filter_env = accent ? 1.0f : 0.78f;
    float vel = (float)velocity * SP1_DSP_INV_127;
    if (vel < 0.15f) {
        vel = 0.15f;
    }
    c->velocity_gain = vel * (accent ? 1.15f : 1.0f);
    c->svf_decim = 0U;
    c->active = true;
}

void sp1_dub_voices_trigger_sub(sp1_dub_synth_t *synth,
                                uint8_t midi_note,
                                uint8_t velocity,
                                bool accent,
                                bool slide,
                                uint32_t gate_frames) {
    if (synth == NULL) {
        return;
    }
    sp1_dub_sub_t *s = &synth->sub;
    /* Keep Sub Bass locked in C1..B2 (MIDI 24..47) */
    while (midi_note > 47U) {
        midi_note = (uint8_t)(midi_note - 12U);
    }
    while (midi_note < 24U) {
        midi_note = (uint8_t)(midi_note + 12U);
    }
    s->target_freq_hz = midi_to_hz_dub(midi_note);
    if (!slide || !s->active) {
        s->current_freq_hz = s->target_freq_hz;
    }

    float vel = (float)velocity * SP1_DSP_INV_127;
    if (vel < 0.15f) {
        vel = 0.15f;
    }
    s->velocity_gain = vel * (accent ? 1.12f : 1.0f);
    s->gate_frames_rem = (gate_frames > 0U) ? gate_frames : 4800U;
    s->gate_open = true;
    s->active = true;
}

void sp1_dub_voices_release_sub(sp1_dub_synth_t *synth) {
    if (synth == NULL) {
        return;
    }
    synth->sub.gate_open = false;
    synth->sub.gate_frames_rem = 0U;
}

void sp1_dub_voices_trigger_perc(sp1_dub_synth_t *synth, uint8_t velocity, bool accent) {
    if (synth == NULL) {
        return;
    }
    sp1_dub_perc_t *p = &synth->perc;
    p->phase_rim1 = 0U;
    p->phase_rim2 = 0U;
    p->amp_env = 1.0f;
    p->rim_env = 1.0f;
    float vel = (float)velocity * SP1_DSP_INV_127;
    if (vel < 0.15f) {
        vel = 0.15f;
    }
    p->velocity_gain = vel * (accent ? 1.18f : 1.0f);
    p->active = true;
}

void sp1_dub_voices_set_chord_engine(sp1_dub_synth_t *synth, sp1_dub_chord_engine_t engine) {
    if (synth == NULL) {
        return;
    }
    if ((uint32_t)engine >= (uint32_t)SP1_DUB_ENGINE_COUNT) {
        engine = SP1_DUB_ENGINE_VA_SAW;
    }
    synth->chord.engine = (uint8_t)engine;
    synth->chord.engine_param = ((float)engine + 0.5f) * 0.25f;
}

void sp1_dub_voices_set_chord_voicing(sp1_dub_synth_t *synth, sp1_dub_voicing_t voicing) {
    if (synth == NULL) {
        return;
    }
    if ((uint32_t)voicing >= (uint32_t)SP1_DUB_VOICING_COUNT) {
        voicing = SP1_DUB_VOICING_MIN7;
    }
    synth->chord.voicing = (uint8_t)voicing;
    update_chord_pitches(&synth->chord);
}

void sp1_dub_voices_set_chord_inversion(sp1_dub_synth_t *synth, uint8_t inversion) {
    if (synth == NULL) {
        return;
    }
    synth->chord.inversion = (uint8_t)(inversion & 3U);
    update_chord_pitches(&synth->chord);
}

void sp1_dub_voices_set_voice_param(sp1_dub_synth_t *synth,
                                    uint8_t track,
                                    uint8_t param_idx,
                                    float norm_0_to_1) {
    if (synth == NULL || track >= SP1_DUB_NUM_TRACKS || param_idx >= SP1_DUB_NUM_VOICE_PARAMS) {
        return;
    }
    const float v = clamp01_v(norm_0_to_1);
    switch ((sp1_dub_track_t)track) {
        case SP1_DUB_TRACK_KICK:
            if (param_idx == 0U) { synth->kick.tune_param = v; }
            else if (param_idx == 1U) { synth->kick.decay_param = v; }
            else if (param_idx == 2U) { synth->kick.punch_param = v; }
            else { synth->kick.drive_param = v; }
            update_kick_coeffs(&synth->kick, synth->bpm);
            break;

        case SP1_DUB_TRACK_CHORD:
            if (param_idx == 0U) { synth->chord.cutoff_param = v; }
            else if (param_idx == 1U) { synth->chord.decay_param = v; }
            else if (param_idx == 2U) { synth->chord.res_env_param = v; }
            else { synth->chord.engine_param = v; }
            update_chord_coeffs(&synth->chord);
            break;

        case SP1_DUB_TRACK_SUB:
            if (param_idx == 0U) { synth->sub.tone_param = v; }
            else if (param_idx == 1U) { synth->sub.decay_param = v; }
            else if (param_idx == 2U) { synth->sub.slide_param = v; }
            else { synth->sub.duck_param = v; }
            update_sub_coeffs(&synth->sub);
            break;

        case SP1_DUB_TRACK_PERC:
            if (param_idx == 0U) { synth->perc.pitch_param = v; }
            else if (param_idx == 1U) { synth->perc.morph_param = v; }
            else if (param_idx == 2U) { synth->perc.decay_param = v; }
            else { synth->perc.cutoff_param = v; }
            update_perc_coeffs(&synth->perc);
            break;

        default:
            break;
    }
}

float sp1_dub_voices_get_voice_param(const sp1_dub_synth_t *synth,
                                     uint8_t track,
                                     uint8_t param_idx) {
    if (synth == NULL || track >= SP1_DUB_NUM_TRACKS || param_idx >= SP1_DUB_NUM_VOICE_PARAMS) {
        return 0.0f;
    }
    switch ((sp1_dub_track_t)track) {
        case SP1_DUB_TRACK_KICK:
            if (param_idx == 0U) { return synth->kick.tune_param; }
            if (param_idx == 1U) { return synth->kick.decay_param; }
            if (param_idx == 2U) { return synth->kick.punch_param; }
            return synth->kick.drive_param;
        case SP1_DUB_TRACK_CHORD:
            if (param_idx == 0U) { return synth->chord.cutoff_param; }
            if (param_idx == 1U) { return synth->chord.decay_param; }
            if (param_idx == 2U) { return synth->chord.res_env_param; }
            return synth->chord.engine_param;
        case SP1_DUB_TRACK_SUB:
            if (param_idx == 0U) { return synth->sub.tone_param; }
            if (param_idx == 1U) { return synth->sub.decay_param; }
            if (param_idx == 2U) { return synth->sub.slide_param; }
            return synth->sub.duck_param;
        case SP1_DUB_TRACK_PERC:
            if (param_idx == 0U) { return synth->perc.pitch_param; }
            if (param_idx == 1U) { return synth->perc.morph_param; }
            if (param_idx == 2U) { return synth->perc.decay_param; }
            return synth->perc.cutoff_param;
        default:
            return 0.0f;
    }
}

void sp1_dub_voices_set_track_mix(sp1_dub_synth_t *synth,
                                  uint8_t track,
                                  float level_0_to_1,
                                  float pan_0_to_1,
                                  float delay_send_0_to_1,
                                  float tone_0_to_1) {
    if (synth == NULL || track >= SP1_DUB_NUM_TRACKS) {
        return;
    }
    sp1_track_strip_t *st = &synth->strips[track];
    st->level_gain = clamp01_v(level_0_to_1) * 1.10f;
    const float pan = clamp01_v(pan_0_to_1);
    st->pan_l = (pan <= 0.5f) ? 1.0f : (2.0f * (1.0f - pan));
    st->pan_r = (pan >= 0.5f) ? 1.0f : (2.0f * pan);
    st->delay_send = clamp01_v(delay_send_0_to_1);

    const float tone = clamp01_v(tone_0_to_1);
    if (tone >= 0.45f && tone <= 0.55f) {
        st->tone_mode = 0U;
    } else if (tone < 0.45f) {
        st->tone_mode = 1U;
        const float norm = tone * 2.2222222f; /* / 0.45f */
        st->tone_g = onepole_g_48k(180.0f + (7800.0f * norm * norm));
    } else {
        st->tone_mode = 2U;
        const float norm = (tone - 0.55f) * 2.2222222f;
        st->tone_g = onepole_g_48k(60.0f + (4400.0f * norm * norm));
    }
}

void sp1_dub_voices_set_surface(sp1_dub_synth_t *synth, float level_0_to_1) {
    if (synth == NULL) {
        return;
    }
    synth->surface.level = clamp01_v(level_0_to_1);
}

/* ── Per-Sample Voice Tick Helpers (Zero Division, Explicit 'f') ─────────── */

static float tick_kick(sp1_dub_kick_t *k, float *out_duck) {
    /* Fast attack (~2 ms) then tempo-scaled release on side-chain ducking follower */
    if (k->duck_target > 0.0f) {
        k->duck_env += 0.025f * (k->duck_target - k->duck_env);
        if (k->duck_env >= (k->duck_target - 0.01f)) {
            k->duck_env = k->duck_target;
            k->duck_target = 0.0f;
        }
    } else if (k->duck_env > SP1_DSP_ENV_FLOOR) {
        k->duck_env *= k->duck_release_coeff;
        if (k->duck_env < SP1_DSP_ENV_FLOOR) {
            k->duck_env = 0.0f;
        }
    }
    *out_duck = k->duck_env;

    if (!k->active) {
        return 0.0f;
    }

    const float freq_hz = k->base_freq_hz + (k->pitch_span_hz * k->pitch_env);
    k->phase += sp1_hz_to_phase_inc(freq_hz);

    const float sine_s = sp1_sine_lut(k->phase);
    const float tri_s = sp1_triangle_osc(k->phase);
    const float body = (sine_s * 0.85f) + (tri_s * 0.15f);
    const float click = sp1_sine_lut(k->phase << 2U) * k->click_env * (0.10f + (0.28f * k->punch_param));

    float s = (body + click) * k->amp_env * k->velocity_gain;
    const float drive = 1.0f + (1.65f * k->drive_param);
    s = sp1_soft_clip(s * drive);

    /* Gentle 1-pole LP */
    k->lp_z += k->lp_g * (s - k->lp_z);
    if (fabsf(k->lp_z) < SP1_DSP_DENORMAL_FLOOR) {
        k->lp_z = 0.0f;
    }

    k->amp_env *= k->amp_decay_coeff;
    k->pitch_env *= k->pitch_decay_coeff;
    k->click_env *= k->click_decay_coeff;
    if (k->amp_env < SP1_DSP_ENV_FLOOR) {
        k->amp_env = 0.0f;
        k->active = false;
    }

    return k->lp_z * 0.92f;
}

static void tick_chord(sp1_dub_chord_t *c, float kick_duck, float *out_l, float *out_r) {
    if (!c->active) {
        *out_l = 0.0f;
        *out_r = 0.0f;
        return;
    }

    /* Update stereo SVF coefficients every 16 samples to save Cortex-M4F cycles */
    if (c->svf_decim == 0U) {
        const float base_cut = 140.0f + (3600.0f * c->cutoff_param * c->cutoff_param);
        const float env_span = (350.0f + (5200.0f * c->res_env_param)) * c->filter_env;
        const float cutoff_hz = base_cut + env_span;
        const float q = 0.85f + (6.8f * c->res_env_param); /* Q up to ~7.65 */
        sp1_svf_set_params(&c->svf_l, cutoff_hz, q);
        sp1_svf_set_params(&c->svf_r, cutoff_hz * 1.03f, q);
    }
    c->svf_decim = (uint8_t)((c->svf_decim + 1U) & 15U);

    float sum_l = 0.0f;
    float sum_r = 0.0f;
    const float harm = 0.35f + (0.65f * c->engine_param);

    for (uint32_t i = 0U; i < SP1_DUB_CHORD_NOTES; ++i) {
        c->phase[i] += c->phase_inc[i];
        float osc;
        switch ((sp1_dub_chord_engine_t)c->engine) {
            case SP1_DUB_ENGINE_VA_SAW: {
                /* Warm sawtooth ramp with subtle soft-clipping */
                const float saw = ((float)(c->phase[i] >> 16U) * SP1_DSP_INV_65536 * 2.0f) - 1.0f;
                osc = saw * 0.72f;
                break;
            }
            case SP1_DUB_ENGINE_FM_GLASS: {
                c->mod_phase[i] += c->mod_inc[i];
                const float mod = sp1_sine_lut(c->mod_phase[i]);
                const float mod_scale = (0.35f + (0.95f * harm)) * c->filter_env * 650000000.0f;
                const uint32_t pm = c->phase[i] + (uint32_t)(int32_t)(mod * mod_scale);
                osc = sp1_sine_lut(pm) * 0.80f;
                break;
            }
            case SP1_DUB_ENGINE_ORGAN: {
                const float f1 = sp1_sine_lut(c->phase[i]);
                const float f2 = sp1_sine_lut(c->phase[i] << 1U);
                const float f3 = sp1_sine_lut(c->phase[i] * 3U);
                osc = sp1_soft_clip((f1 + (0.35f * f2) + (0.15f * f3)) * 0.75f);
                break;
            }
            case SP1_DUB_ENGINE_WAVEFOLD:
            default: {
                const float tri = sp1_triangle_osc(c->phase[i]);
                const float fold_drive = 1.15f + (1.45f * harm);
                osc = sp1_wavefold_lut(tri * fold_drive) * 0.72f;
                break;
            }
        }

        /* Odd/even note stereo spread for wide dub chord image */
        if ((i & 1U) == 0U) {
            sum_l += osc * 0.34f;
            sum_r += osc * 0.18f;
        } else {
            sum_l += osc * 0.18f;
            sum_r += osc * 0.34f;
        }
    }

    float lp_l = 0.0f;
    float bp_l = 0.0f;
    float lp_r = 0.0f;
    float bp_r = 0.0f;
    sp1_svf_process(&c->svf_l, sum_l, &lp_l, &bp_l, NULL);
    sp1_svf_process(&c->svf_r, sum_r, &lp_r, &bp_r, NULL);

    /* Subtle LP/BP blend for dub stab midrange bite */
    const float filt_l = lp_l + (0.20f * bp_l);
    const float filt_r = lp_r + (0.20f * bp_r);

    /* Smooth anti-click attack from current amp_env (~1.8 ms), then exponential decay */
    if (c->in_attack) {
        c->amp_env += 0.025f * (1.0f - c->amp_env);
        if (c->amp_env >= 0.99f) {
            c->amp_env = 1.0f;
            c->in_attack = false;
        }
    } else {
        c->amp_env *= c->amp_decay_coeff;
        if (c->amp_env < SP1_DSP_ENV_FLOOR) {
            c->amp_env = 0.0f;
            c->active = false;
        }
    }

    const float duck_gain = 1.0f - (0.25f * kick_duck);
    const float env = c->amp_env * c->velocity_gain * duck_gain;

    *out_l = sp1_soft_clip(filt_l * env * 1.15f);
    *out_r = sp1_soft_clip(filt_r * env * 1.15f);

    c->filter_env *= c->filter_decay_coeff;
}

static float tick_sub(sp1_dub_sub_t *s, float kick_duck) {
    if (!s->active) {
        return 0.0f;
    }

    /* Legato pitch glide */
    s->current_freq_hz += s->slide_coeff * (s->target_freq_hz - s->current_freq_hz);
    s->phase += sp1_hz_to_phase_inc(s->current_freq_hz);

    const float sine_s = sp1_sine_lut(s->phase);
    const float tri_s = sp1_triangle_osc(s->phase);
    const float raw = (sine_s * (1.0f - (0.45f * s->tone_param))) +
                      (tri_s * (0.45f * s->tone_param));

    const float sat = sp1_soft_clip(raw * (1.0f + (1.20f * s->tone_param)));

    /* ~35 Hz DC/rumble 1-pole HPF (g = 0.00456f @ 48 kHz) */
    s->hp_z += 0.00456f * (sat - s->hp_z);
    if (fabsf(s->hp_z) < SP1_DSP_DENORMAL_FLOOR) {
        s->hp_z = 0.0f;
    }
    const float hp = sat - s->hp_z;

    if (s->gate_open) {
        s->amp_env += 0.012f * (1.0f - s->amp_env); /* ~2 ms anti-click attack */
        if (s->gate_frames_rem > 0U) {
            s->gate_frames_rem--;
            if (s->gate_frames_rem == 0U) {
                s->gate_open = false;
            }
        }
    } else {
        s->amp_env *= s->amp_decay_coeff;
        if (s->amp_env < SP1_DSP_ENV_FLOOR) {
            s->amp_env = 0.0f;
            s->active = false;
        }
    }

    const float duck_gain = 1.0f - (s->duck_param * kick_duck);
    return hp * s->amp_env * s->velocity_gain * duck_gain * 0.78f;
}

static float tick_perc(sp1_dub_perc_t *p) {
    if (!p->active) {
        return 0.0f;
    }

    /* Morph weights: 0.0 = Rimshot, 0.5 = Dub Hi-Hat, 1.0 = Shaker */
    const float m = p->morph_param;
    const float w_rim = (m < 0.5f) ? (1.0f - (2.0f * m)) : 0.0f;
    const float w_shaker = (m > 0.5f) ? ((m - 0.5f) * 2.0f) : 0.0f;
    const float w_hat = 1.0f - w_rim - w_shaker;

    float sig = 0.0f;

    /* 1. Woody dual-ping Rimshot / Woodblock */
    if (w_rim > 0.001f) {
        const float pitch_scale = 0.65f + (0.95f * p->pitch_param);
        p->phase_rim1 += sp1_hz_to_phase_inc(430.0f * pitch_scale);
        p->phase_rim2 += sp1_hz_to_phase_inc(1180.0f * pitch_scale);
        const float rim = (sp1_sine_lut(p->phase_rim1) * 0.65f) +
                          (sp1_sine_lut(p->phase_rim2) * 0.45f);
        sig += rim * p->rim_env * w_rim;
    }

    /* 2 & 3. Single-clocked 48 kHz SVF for Metallic Dub Hi-Hat (HP) + Shaker (BP) */
    if ((w_hat + w_shaker) > 0.001f) {
        float metal = 0.0f;
        if (w_hat > 0.001f) {
            uint32_t xor_acc = 0U;
            for (uint32_t i = 0U; i < SP1_DUB_PERC_HAT_OSCS; ++i) {
                p->phase_hat[i] += p->inc_hat[i];
                xor_acc ^= (p->phase_hat[i] >> 31U);
            }
            metal = (xor_acc != 0U) ? 0.55f : -0.55f;
        }
        const float n = sp1_xorshift32_noise(&p->rng);
        const float svf_in = (metal * w_hat) + (n * ((0.45f * w_hat) + w_shaker));
        float bp = 0.0f;
        float hp = 0.0f;
        sp1_svf_process(&p->svf, svf_in, NULL, &bp, &hp);
        sig += ((hp * w_hat) + (bp * w_shaker * 1.15f)) * p->amp_env;
    }

    p->amp_env *= p->amp_decay_coeff;
    p->rim_env *= p->rim_decay_coeff;
    if (p->amp_env < SP1_DSP_ENV_FLOOR && p->rim_env < SP1_DSP_ENV_FLOOR) {
        p->amp_env = 0.0f;
        p->rim_env = 0.0f;
        p->active = false;
    }

    return sp1_soft_clip(sig * p->velocity_gain) * 0.65f;
}

static float tick_surface(sp1_dub_surface_t *sf) {
    if (sf->level <= 0.005f) {
        return 0.0f;
    }

    const float n = sp1_xorshift32_noise(&sf->rng);

    /* Band-limited pink-ish tape hiss (~300 Hz .. 4.5 kHz, -48 dB .. -28 dB) */
    sf->hiss_lp_z += 0.35f * (n - sf->hiss_lp_z);
    sf->hiss_hp_z += 0.04f * (sf->hiss_lp_z - sf->hiss_hp_z);
    const float hiss = (sf->hiss_lp_z - sf->hiss_hp_z) * (0.004f + (0.032f * sf->level));

    /* Sparse vinyl crackle impulses passed through gentle 1.5..5 kHz BP pair */
    const float thresh = 0.9992f - (0.0012f * sf->level);
    float imp = 0.0f;
    if (n > thresh) {
        imp = 0.65f * sf->level;
    } else if (n < -thresh) {
        imp = -0.45f * sf->level;
    }
    sf->crackle_lp_z += 0.42f * (imp - sf->crackle_lp_z);
    sf->crackle_hp_z += 0.16f * (sf->crackle_lp_z - sf->crackle_hp_z);
    const float crackle = (sf->crackle_lp_z - sf->crackle_hp_z) * 0.35f;

    if (fabsf(sf->hiss_lp_z) < SP1_DSP_DENORMAL_FLOOR) { sf->hiss_lp_z = 0.0f; }
    if (fabsf(sf->hiss_hp_z) < SP1_DSP_DENORMAL_FLOOR) { sf->hiss_hp_z = 0.0f; }
    if (fabsf(sf->crackle_lp_z) < SP1_DSP_DENORMAL_FLOOR) { sf->crackle_lp_z = 0.0f; }
    if (fabsf(sf->crackle_hp_z) < SP1_DSP_DENORMAL_FLOOR) { sf->crackle_hp_z = 0.0f; }

    return hiss + crackle;
}

static void dispatch_trigger(sp1_dub_synth_t *synth, const sp1_seq_trigger_event_t *ev) {
    switch ((sp1_dub_track_t)ev->track) {
        case SP1_DUB_TRACK_KICK:
            sp1_dub_voices_trigger_kick(synth, ev->velocity, ev->accent);
            break;
        case SP1_DUB_TRACK_CHORD:
            sp1_dub_voices_trigger_chord(synth, ev->midi_note, ev->velocity, ev->accent);
            break;
        case SP1_DUB_TRACK_SUB:
            sp1_dub_voices_trigger_sub(synth, ev->midi_note, ev->velocity,
                                       ev->accent, ev->slide, ev->gate_frames);
            break;
        case SP1_DUB_TRACK_PERC:
            sp1_dub_voices_trigger_perc(synth, ev->velocity, ev->accent);
            break;
        default:
            break;
    }
}

void sp1_dub_voices_render_block(sp1_dub_synth_t *synth,
                                 const sp1_seq_trigger_event_t *triggers,
                                 uint32_t num_triggers,
                                 float *out_dry_l,
                                 float *out_dry_r,
                                 float *out_send_l,
                                 float *out_send_r,
                                 float *out_throw_l,
                                 float *out_throw_r,
                                 float *out_duck_env,
                                 uint32_t num_frames) {
    if (synth == NULL || out_dry_l == NULL || out_dry_r == NULL ||
        out_send_l == NULL || out_send_r == NULL || num_frames == 0U) {
        return;
    }

    uint32_t trig_idx = 0U;
    sp1_track_strip_t *st_kick = &synth->strips[SP1_DUB_TRACK_KICK];
    sp1_track_strip_t *st_chord = &synth->strips[SP1_DUB_TRACK_CHORD];
    sp1_track_strip_t *st_sub = &synth->strips[SP1_DUB_TRACK_SUB];
    sp1_track_strip_t *st_perc = &synth->strips[SP1_DUB_TRACK_PERC];

    for (uint32_t n = 0U; n < num_frames; ++n) {
        while (triggers != NULL && trig_idx < num_triggers &&
               triggers[trig_idx].block_offset <= n) {
            dispatch_trigger(synth, &triggers[trig_idx]);
            trig_idx++;
        }

        float duck = 0.0f;
        float kick_s = tick_kick(&synth->kick, &duck);
        if (out_duck_env != NULL) {
            out_duck_env[n] = duck;
        }

        float chord_l = 0.0f;
        float chord_r = 0.0f;
        tick_chord(&synth->chord, duck, &chord_l, &chord_r);

        float sub_s = tick_sub(&synth->sub, duck);
        float perc_s = tick_perc(&synth->perc);
        const float surf_s = tick_surface(&synth->surface);

        /* Apply per-track channel strips (tone + level + pan + send) */
        apply_strip_tone(st_kick, &kick_s);
        kick_s *= st_kick->level_gain;

        apply_strip_tone(st_chord, &chord_l);
        apply_strip_tone_state(st_chord->tone_mode, st_chord->tone_g,
                               &synth->chord_tone_z_r, &chord_r);
        chord_l *= st_chord->level_gain * st_chord->pan_l;
        chord_r *= st_chord->level_gain * st_chord->pan_r;

        apply_strip_tone(st_sub, &sub_s);
        sub_s *= st_sub->level_gain;

        apply_strip_tone(st_perc, &perc_s);
        perc_s *= st_perc->level_gain;

        const float kick_l = kick_s * st_kick->pan_l;
        const float kick_r = kick_s * st_kick->pan_r;
        const float sub_l = sub_s * st_sub->pan_l;
        const float sub_r = sub_s * st_sub->pan_r;
        const float perc_l = perc_s * st_perc->pan_l;
        const float perc_r = perc_s * st_perc->pan_r;

        out_dry_l[n] = kick_l + chord_l + sub_l + perc_l + (surf_s * 0.65f);
        out_dry_r[n] = kick_r + chord_r + sub_r + perc_r + (surf_s * 0.65f);

        out_send_l[n] = (kick_l * st_kick->delay_send) +
                        (chord_l * st_chord->delay_send) +
                        (sub_l * st_sub->delay_send) +
                        (perc_l * st_perc->delay_send) +
                        (surf_s * 0.35f);
        out_send_r[n] = (kick_r * st_kick->delay_send) +
                        (chord_r * st_chord->delay_send) +
                        (sub_r * st_sub->delay_send) +
                        (perc_r * st_perc->delay_send) +
                        (surf_s * 0.35f);

        if (out_throw_l != NULL && out_throw_r != NULL) {
            /* Pre-send Chord + Perc stereo bus for 100% THROW boost */
            out_throw_l[n] = (chord_l * (1.0f - st_chord->delay_send)) +
                             (perc_l * (1.0f - st_perc->delay_send));
            out_throw_r[n] = (chord_r * (1.0f - st_chord->delay_send)) +
                             (perc_r * (1.0f - st_perc->delay_send));
        }
    }
}
