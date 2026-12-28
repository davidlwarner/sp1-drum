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

/* Fast control-rate exponential decay coeff: exp(-k / (sec * 48000)) ~= 1 - x + 0.5*x^2
 * (accurate to <1e-5 for tau >= 2 ms, zero libm expf() stalls during fader sweeps). */
static inline float fast_decay_coeff(float k_over_tau_sec) {
    float x = k_over_tau_sec * SP1_DSP_INV_FS_HZ;
    if (x < 0.0f) {
        x = 0.0f;
    } else if (x > 0.25f) {
        x = 0.25f;
    }
    return 1.0f - x + (0.5f * x * x);
}

static void update_kick_coeffs(sp1_dub_kick_t *k, float bpm) {
    k->base_freq_hz = 36.0f + (34.0f * k->tune_param); /* 36..70 Hz */
    const float decay_sec = 0.080f + (0.370f * k->decay_param); /* 80..450 ms */
    k->amp_decay_coeff = fast_decay_coeff(4.5f / decay_sec);
    k->pitch_decay_coeff = fast_decay_coeff(1.0f / (0.016f + (0.022f * k->punch_param)));
    k->click_decay_coeff = fast_decay_coeff(1.0f / 0.0028f);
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
    k->duck_release_coeff = fast_decay_coeff(3.5f / duck_sec);
}

static void update_chord_coeffs(sp1_dub_chord_t *c) {
    const float decay_sec = 0.055f + (0.745f * c->decay_param * c->decay_param); /* 55..800 ms */
    c->amp_decay_coeff = fast_decay_coeff(4.5f / decay_sec);
    c->filter_decay_coeff = fast_decay_coeff(5.5f / (0.035f + (0.45f * c->decay_param)));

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
        float dt = hz * (2.0f * SP1_DSP_INV_FS_HZ); /* 24 kHz normalized step */
        if (dt < 1.0e-5f) {
            dt = 1.0e-5f;
        } else if (dt > 0.45f) {
            dt = 0.45f;
        }
        c->blep_dt[i] = dt;
        c->blep_inv_dt[i] = 1.0f / dt;
        /* FM Glass modulator ratio: 2.0x on notes 0/2, 3.0x on notes 1/3 */
        const float ratio = ((i & 1U) == 0U) ? 2.0f : 3.0f;
        c->mod_inc[i] = sp1_hz_to_phase_inc(hz * ratio);
    }
}

static void update_sub_coeffs(sp1_dub_sub_t *s) {
    const float decay_sec = 0.080f + (0.720f * s->decay_param); /* 80..800 ms */
    s->amp_decay_coeff = fast_decay_coeff(4.0f / decay_sec);
    const float slide_sec = 0.008f + (0.140f * s->slide_param); /* 8..148 ms */
    s->slide_coeff = 1.0f - fast_decay_coeff(1.0f / slide_sec);
}

static void update_perc_coeffs(sp1_dub_perc_t *p) {
    const float pitch_scale = 0.60f + (1.10f * p->pitch_param);
    for (uint32_t i = 0U; i < SP1_DUB_PERC_HAT_OSCS; ++i) {
        p->inc_hat[i] = sp1_hz_to_phase_inc(k_dub_hat_base_hz[i] * pitch_scale);
    }
    const float decay_sec = 0.020f + (0.280f * p->decay_param * p->decay_param); /* 20..300 ms */
    p->amp_decay_coeff = fast_decay_coeff(4.5f / decay_sec);
    p->rim_decay_coeff = fast_decay_coeff(4.5f / (0.015f + (0.045f * p->decay_param)));

    const float cutoff_hz = 800.0f + (9200.0f * p->cutoff_param * p->cutoff_param);
    const float q = 1.2f + (2.5f * (1.0f - fabsf((p->morph_param * 2.0f) - 1.0f)));
    sp1_svf_set_params(&p->svf, cutoff_hz, q);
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

void sp1_dub_voices_get_kit_preset(uint8_t kit_idx,
                                   float out_params[SP1_DUB_NUM_TRACKS][SP1_DUB_NUM_VOICE_PARAMS],
                                   uint8_t *out_voicing,
                                   float *out_surface) {
    if (kit_idx >= SP1_DUB_NUM_KITS) {
        kit_idx = 0U;
    }
    if (out_params != NULL) {
        memcpy(out_params, k_dub_kit_params[kit_idx],
               sizeof(k_dub_kit_params[kit_idx]));
    }
    if (out_voicing != NULL) {
        *out_voicing = k_dub_kit_voicing[kit_idx];
    }
    if (out_surface != NULL) {
        *out_surface = k_dub_kit_surface[kit_idx];
    }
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

    if (!c->active) {
        c->prev_cl = 0.0f;
        c->prev_cr = 0.0f;
        c->have_prev = false;
    }
    /* Smooth attack from current amp_env to avoid clicks on retrigger while ringing */
    c->in_attack = true;
    c->filter_env = accent ? 1.0f : 0.78f;
    float vel = (float)velocity * SP1_DSP_INV_127;
    if (vel < 0.15f) {
        vel = 0.15f;
    }
    c->velocity_gain = vel * (accent ? 1.15f : 1.0f);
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

/* ── Register-Resident Voice Segment Renderers (Cortex-M4F 2 KB ICACHE) ─── */

#if defined(__GNUC__) || defined(__clang__)
#define SP1_DUB_NOINLINE __attribute__((noinline))
#else
#define SP1_DUB_NOINLINE
#endif

static inline void dub_svf_set_params_local(sp1_svf_t *f, float cutoff_hz, float q) {
    float w = cutoff_hz * SP1_DSP_INV_FS_HZ;
    if (w < 0.0004f) {
        w = 0.0004f;
    } else if (w > 0.42f) {
        w = 0.42f;
    }
    if (q < 0.5f) {
        q = 0.5f;
    } else if (q > 12.0f) {
        q = 12.0f;
    }
    const float x = 3.14159265f * w;
    const float x2 = x * x;
    const float g = (x * (15.0f - x2)) / (15.0f - (6.0f * x2));
    const float k = 1.0f / q;
    f->k = k;
    f->a1 = 1.0f / (1.0f + (g * (g + k)));
    f->a2 = g * f->a1;
    f->a3 = g * f->a2;
}

static SP1_DUB_NOINLINE void render_kick_segment(sp1_dub_kick_t *k,
                                                 sp1_track_strip_t *st,
                                                 float *out_dry_l,
                                                 float *out_dry_r,
                                                 float *out_send_l,
                                                 float *out_send_r,
                                                 float *out_duck_env,
                                                 uint32_t start,
                                                 uint32_t end) {
    float duck_env = k->duck_env;
    float duck_target = k->duck_target;
    const float duck_rel = k->duck_release_coeff;

    if (!k->active) {
        if (duck_target > 0.0f || duck_env > SP1_DSP_ENV_FLOOR) {
            for (uint32_t i = start; i < end; ++i) {
                if (duck_target > 0.0f) {
                    duck_env += 0.025f * (duck_target - duck_env);
                    if (duck_env >= (duck_target - 0.01f)) {
                        duck_env = duck_target;
                        duck_target = 0.0f;
                    }
                } else if (duck_env > SP1_DSP_ENV_FLOOR) {
                    duck_env *= duck_rel;
                    if (duck_env < SP1_DSP_ENV_FLOOR) {
                        duck_env = 0.0f;
                    }
                }
                if (out_duck_env != NULL) {
                    out_duck_env[i] = duck_env;
                }
            }
            k->duck_env = duck_env;
            k->duck_target = duck_target;
        }
        return;
    }

    uint32_t phase = k->phase;
    float amp_env = k->amp_env;
    float pitch_env = k->pitch_env;
    float click_env = k->click_env;
    float lp_z = k->lp_z;

    const uint32_t base_inc = sp1_hz_to_phase_inc(k->base_freq_hz);
    const float pitch_span_inc_f = k->pitch_span_hz * SP1_DSP_PHASE_SCALE;
    const float click_scale = 0.10f + (0.28f * k->punch_param);
    const float drive = 1.0f + (1.65f * k->drive_param);
    const float lp_g = k->lp_g;
    const float amp_decay = k->amp_decay_coeff;
    const float pitch_decay = k->pitch_decay_coeff;
    const float click_decay = k->click_decay_coeff;
    const float vel_gain = k->velocity_gain;

    const float ch_gain = 0.92f * st->level_gain;
    const float gain_l = ch_gain * st->pan_l;
    const float gain_r = ch_gain * st->pan_r;
    const float send_l = gain_l * st->delay_send;
    const float send_r = gain_r * st->delay_send;
    const bool has_send = (st->delay_send > 0.001f);
    const uint8_t tone_mode = st->tone_mode;
    const float tone_g = st->tone_g;
    float tone_z = st->tone_z;
    bool active = true;

    for (uint32_t i = start; i < end; ++i) {
        if (duck_target > 0.0f) {
            duck_env += 0.025f * (duck_target - duck_env);
            if (duck_env >= (duck_target - 0.01f)) {
                duck_env = duck_target;
                duck_target = 0.0f;
            }
        } else if (duck_env > SP1_DSP_ENV_FLOOR) {
            duck_env *= duck_rel;
            if (duck_env < SP1_DSP_ENV_FLOOR) {
                duck_env = 0.0f;
            }
        }
        if (out_duck_env != NULL) {
            out_duck_env[i] = duck_env;
        }

        if (!active) {
            continue;
        }

        phase += base_inc + (uint32_t)(pitch_span_inc_f * pitch_env);
        const float body = (sp1_sine_lut(phase) * 0.85f) +
                           (sp1_triangle_osc(phase + 0x40000000U) * 0.15f);
        float click = 0.0f;
        if (click_env > SP1_DSP_ENV_FLOOR) {
            click = sp1_sine_lut(phase << 2U) * click_env * click_scale;
            click_env *= click_decay;
        }
        const float s = sp1_soft_clip((body + click) * amp_env * vel_gain * drive);

        lp_z += lp_g * (s - lp_z);
        float out = lp_z;
        if (tone_mode != 0U) {
            tone_z += tone_g * (out - tone_z);
            out = (tone_mode == 1U) ? tone_z : (out - tone_z);
        }

        out_dry_l[i] += out * gain_l;
        out_dry_r[i] += out * gain_r;
        if (has_send) {
            out_send_l[i] += out * send_l;
            out_send_r[i] += out * send_r;
        }

        amp_env *= amp_decay;
        pitch_env *= pitch_decay;
        if (amp_env < SP1_DSP_ENV_FLOOR) {
            amp_env = 0.0f;
            active = false;
        }
    }

#if !defined(__ARM_FP) || (__ARM_FP == 0)
    if (fabsf(lp_z) < SP1_DSP_DENORMAL_FLOOR) { lp_z = 0.0f; }
    if (fabsf(tone_z) < SP1_DSP_DENORMAL_FLOOR) { tone_z = 0.0f; }
#endif
    k->phase = phase;
    k->amp_env = amp_env;
    k->pitch_env = pitch_env;
    k->click_env = click_env;
    k->lp_z = lp_z;
    k->duck_env = duck_env;
    k->duck_target = duck_target;
    k->active = active;
    st->tone_z = tone_z;
}

/* Division-free PolyBLEP residual for band-limited 24 kHz VA Sawtooth */
static inline float dub_poly_blep(float t, float dt, float inv_dt) {
    if (t < dt) {
        const float x = t * inv_dt;
        return (x + x) - (x * x) - 1.0f;
    }
    if (t > (1.0f - dt)) {
        const float x = (t - 1.0f) * inv_dt;
        return (x * x) + (x + x) + 1.0f;
    }
    return 0.0f;
}

/* Generate 24 kHz (2x decimated) stereo chord oscillator sum (fits in 2 KB ICACHE) */
static SP1_DUB_NOINLINE void render_chord_osc_chunk_24k(sp1_dub_chord_t *c,
                                                        float *osc_l,
                                                        float *osc_r,
                                                        uint32_t count_24k) {
    uint32_t p0 = c->phase[0];
    uint32_t p1 = c->phase[1];
    uint32_t p2 = c->phase[2];
    uint32_t p3 = c->phase[3];
    /* 2x phase increment for 24 kHz tick rate -> exact same musical pitch */
    const uint32_t i0 = c->phase_inc[0] << 1U;
    const uint32_t i1 = c->phase_inc[1] << 1U;
    const uint32_t i2 = c->phase_inc[2] << 1U;
    const uint32_t i3 = c->phase_inc[3] << 1U;

    switch ((sp1_dub_chord_engine_t)c->engine) {
        case SP1_DUB_ENGINE_VA_SAW: {
            const float dt0 = c->blep_dt[0], inv0 = c->blep_inv_dt[0];
            const float dt1 = c->blep_dt[1], inv1 = c->blep_inv_dt[1];
            const float dt2 = c->blep_dt[2], inv2 = c->blep_inv_dt[2];
            const float dt3 = c->blep_dt[3], inv3 = c->blep_inv_dt[3];
            for (uint32_t n = 0U; n < count_24k; ++n) {
                p0 += i0; p1 += i1; p2 += i2; p3 += i3;
                const float t0 = (float)(p0 >> 16U) * SP1_DSP_INV_65536;
                const float t1 = (float)(p1 >> 16U) * SP1_DSP_INV_65536;
                const float t2 = (float)(p2 >> 16U) * SP1_DSP_INV_65536;
                const float t3 = (float)(p3 >> 16U) * SP1_DSP_INV_65536;
                const float o0 = ((2.0f * t0) - 1.0f - dub_poly_blep(t0, dt0, inv0)) * 0.72f;
                const float o1 = ((2.0f * t1) - 1.0f - dub_poly_blep(t1, dt1, inv1)) * 0.72f;
                const float o2 = ((2.0f * t2) - 1.0f - dub_poly_blep(t2, dt2, inv2)) * 0.72f;
                const float o3 = ((2.0f * t3) - 1.0f - dub_poly_blep(t3, dt3, inv3)) * 0.72f;
                const float even = o0 + o2;
                const float odd  = o1 + o3;
                osc_l[n] = (even * 0.34f) + (odd * 0.18f);
                osc_r[n] = (even * 0.18f) + (odd * 0.34f);
            }
            break;
        }
        case SP1_DUB_ENGINE_FM_GLASS: {
            uint32_t m0 = c->mod_phase[0];
            uint32_t m1 = c->mod_phase[1];
            uint32_t m2 = c->mod_phase[2];
            uint32_t m3 = c->mod_phase[3];
            const uint32_t mi0 = c->mod_inc[0] << 1U;
            const uint32_t mi1 = c->mod_inc[1] << 1U;
            const uint32_t mi2 = c->mod_inc[2] << 1U;
            const uint32_t mi3 = c->mod_inc[3] << 1U;
            const float harm = 0.35f + (0.65f * c->engine_param);
            const float mod_scale = (0.35f + (0.95f * harm)) * c->filter_env * 650000000.0f;
            for (uint32_t n = 0U; n < count_24k; ++n) {
                p0 += i0; p1 += i1; p2 += i2; p3 += i3;
                m0 += mi0; m1 += mi1; m2 += mi2; m3 += mi3;
                const float o0 = sp1_sine_lut(p0 + (uint32_t)(int32_t)(sp1_sine_lut(m0) * mod_scale));
                const float o1 = sp1_sine_lut(p1 + (uint32_t)(int32_t)(sp1_sine_lut(m1) * mod_scale));
                const float o2 = sp1_sine_lut(p2 + (uint32_t)(int32_t)(sp1_sine_lut(m2) * mod_scale));
                const float o3 = sp1_sine_lut(p3 + (uint32_t)(int32_t)(sp1_sine_lut(m3) * mod_scale));
                const float even = (o0 + o2) * 0.80f;
                const float odd  = (o1 + o3) * 0.80f;
                osc_l[n] = (even * 0.34f) + (odd * 0.18f);
                osc_r[n] = (even * 0.18f) + (odd * 0.34f);
            }
            c->mod_phase[0] = m0; c->mod_phase[1] = m1;
            c->mod_phase[2] = m2; c->mod_phase[3] = m3;
            break;
        }
        case SP1_DUB_ENGINE_ORGAN: {
            for (uint32_t n = 0U; n < count_24k; ++n) {
                p0 += i0; p1 += i1; p2 += i2; p3 += i3;
                const float o0 = sp1_sine_lut(p0) + (0.40f * sp1_sine_lut(p0 << 1U));
                const float o1 = sp1_sine_lut(p1) + (0.40f * sp1_sine_lut(p1 << 1U));
                const float o2 = sp1_sine_lut(p2) + (0.40f * sp1_sine_lut(p2 << 1U));
                const float o3 = sp1_sine_lut(p3) + (0.40f * sp1_sine_lut(p3 << 1U));
                const float even = (o0 + o2) * 0.65f;
                const float odd  = (o1 + o3) * 0.65f;
                osc_l[n] = sp1_soft_clip((even * 0.34f) + (odd * 0.18f));
                osc_r[n] = sp1_soft_clip((even * 0.18f) + (odd * 0.34f));
            }
            break;
        }
        case SP1_DUB_ENGINE_WAVEFOLD:
        default: {
            const float harm = 0.35f + (0.65f * c->engine_param);
            const float fold_drive = 1.15f + (1.45f * harm);
            for (uint32_t n = 0U; n < count_24k; ++n) {
                p0 += i0; p1 += i1; p2 += i2; p3 += i3;
                const float o0 = sp1_wavefold_lut(sp1_triangle_osc(p0) * fold_drive);
                const float o1 = sp1_wavefold_lut(sp1_triangle_osc(p1) * fold_drive);
                const float o2 = sp1_wavefold_lut(sp1_triangle_osc(p2) * fold_drive);
                const float o3 = sp1_wavefold_lut(sp1_triangle_osc(p3) * fold_drive);
                const float even = (o0 + o2) * 0.72f;
                const float odd  = (o1 + o3) * 0.72f;
                osc_l[n] = (even * 0.34f) + (odd * 0.18f);
                osc_r[n] = (even * 0.18f) + (odd * 0.34f);
            }
            break;
        }
    }

    c->phase[0] = p0; c->phase[1] = p1;
    c->phase[2] = p2; c->phase[3] = p3;
}

static SP1_DUB_NOINLINE void render_chord_segment(sp1_dub_chord_t *c,
                                                  sp1_track_strip_t *st,
                                                  float *chord_tone_z_r,
                                                  const float *duck_buf,
                                                  float *out_dry_l,
                                                  float *out_dry_r,
                                                  float *out_send_l,
                                                  float *out_send_r,
                                                  float *out_throw_l,
                                                  float *out_throw_r,
                                                  uint32_t start,
                                                  uint32_t end) {
    if (!c->active || start >= end) {
        return;
    }

    /* 24 kHz chunk buffer (48 * 2 = 96 frames max -> 1 call per 80-frame sub-block!) */
    float osc_l[48];
    float osc_r[48];

    const float base_cut = 140.0f + (3600.0f * c->cutoff_param * c->cutoff_param);
    const float env_depth = 350.0f + (5200.0f * c->res_env_param);
    const float q = 0.85f + (6.8f * c->res_env_param);
    const float amp_decay_2x = c->amp_decay_coeff * c->amp_decay_coeff;
    const float filt_decay_2x = c->filter_decay_coeff * c->filter_decay_coeff;
    const float vel_gain = c->velocity_gain;

    const float gain_l = st->level_gain * st->pan_l;
    const float gain_r = st->level_gain * st->pan_r;
    const float send_mul = st->delay_send;
    const float throw_mul = 1.0f - send_mul;
    const bool has_throw = (out_throw_l != NULL && out_throw_r != NULL);
    const uint8_t tone_mode = st->tone_mode;
    /* Scale 48 kHz 1-pole tone alpha to exact 24 kHz equivalent (once per segment) */
    const float tone_g_24k = (tone_mode != 0U)
        ? ((2.0f * st->tone_g) / (1.0f + st->tone_g))
        : 0.0f;
    float tone_z_l = st->tone_z;
    float tone_z_r = *chord_tone_z_r;

    float amp_env = c->amp_env;
    float filter_env = c->filter_env;
    bool in_attack = c->in_attack;
    bool active = true;

    float l_ic1 = c->svf_l.ic1eq;
    float l_ic2 = c->svf_l.ic2eq;
    float r_ic1 = c->svf_r.ic1eq;
    float r_ic2 = c->svf_r.ic2eq;
    /* Persist 24 kHz -> 48 kHz upsampler state across blocks to avoid 600 Hz step artifacts */
    float prev_cl = c->prev_cl;
    float prev_cr = c->prev_cr;
    bool have_prev = c->have_prev;

    uint32_t pos = start;
    while (pos < end && active) {
        uint32_t rem = end - pos;
        if (rem > 96U) {
            rem = 96U;
        }
        const uint32_t count_24k = (rem + 1U) >> 1U;

        /* Update shared stereo SVF coefficients per <=96-frame chunk (~600 Hz on HW,
         * never frozen across large offline blocks). */
        const float cutoff_hz = base_cut + (env_depth * filter_env);
        dub_svf_set_params_local(&c->svf_l, cutoff_hz * 2.0f, q);
        const float a1 = c->svf_l.a1;
        const float a2 = c->svf_l.a2;
        const float a3 = c->svf_l.a3;
        c->svf_r.k = c->svf_l.k;
        c->svf_r.a1 = a1;
        c->svf_r.a2 = a2;
        c->svf_r.a3 = a3;

        /* Step 1: 4-voice oscillator bank at 24 kHz */
        render_chord_osc_chunk_24k(c, osc_l, osc_r, count_24k);

        /* Step 2: Stereo SVF + envelope + 2x linear upsample to 48 kHz */
        uint32_t idx = pos;
        for (uint32_t k = 0U; k < count_24k; ++k) {
            const float lv3 = osc_l[k] - l_ic2;
            const float lv1 = (a1 * l_ic1) + (a2 * lv3);
            const float lv2 = l_ic2 + (a2 * l_ic1) + (a3 * lv3);
            l_ic1 = (2.0f * lv1) - l_ic1;
            l_ic2 = (2.0f * lv2) - l_ic2;

            const float rv3 = osc_r[k] - r_ic2;
            const float rv1 = (a1 * r_ic1) + (a2 * rv3);
            const float rv2 = r_ic2 + (a2 * r_ic1) + (a3 * rv3);
            r_ic1 = (2.0f * rv1) - r_ic1;
            r_ic2 = (2.0f * rv2) - r_ic2;

            if (in_attack) {
                amp_env += 0.049f * (1.0f - amp_env);
                if (amp_env >= 0.99f) {
                    amp_env = 1.0f;
                    in_attack = false;
                }
            } else {
                amp_env *= amp_decay_2x;
                if (amp_env < SP1_DSP_ENV_FLOOR) {
                    amp_env = 0.0f;
                    prev_cl = 0.0f;
                    prev_cr = 0.0f;
                    have_prev = false;
                    active = false;
                    break;
                }
            }

            const float duck = (duck_buf != NULL) ? duck_buf[idx] : 0.0f;
            const float env = amp_env * vel_gain * (1.0f - (0.25f * duck)) * 1.15f;

            float cl = sp1_soft_clip((lv2 + (0.20f * lv1)) * env);
            float cr = sp1_soft_clip((rv2 + (0.20f * rv1)) * env);

            if (tone_mode != 0U) {
                tone_z_l += tone_g_24k * (cl - tone_z_l);
                tone_z_r += tone_g_24k * (cr - tone_z_r);
                cl = (tone_mode == 1U) ? tone_z_l : (cl - tone_z_l);
                cr = (tone_mode == 1U) ? tone_z_r : (cr - tone_z_r);
            }

            cl *= gain_l;
            cr *= gain_r;

            const float mid_l = have_prev ? (0.5f * (prev_cl + cl)) : cl;
            const float mid_r = have_prev ? (0.5f * (prev_cr + cr)) : cr;
            prev_cl = cl;
            prev_cr = cr;
            have_prev = true;

            out_dry_l[idx] += mid_l;
            out_dry_r[idx] += mid_r;
            out_send_l[idx] += mid_l * send_mul;
            out_send_r[idx] += mid_r * send_mul;
            if (has_throw) {
                out_throw_l[idx] += mid_l * throw_mul;
                out_throw_r[idx] += mid_r * throw_mul;
            }
            idx++;

            if (idx < end) {
                out_dry_l[idx] += cl;
                out_dry_r[idx] += cr;
                out_send_l[idx] += cl * send_mul;
                out_send_r[idx] += cr * send_mul;
                if (has_throw) {
                    out_throw_l[idx] += cl * throw_mul;
                    out_throw_r[idx] += cr * throw_mul;
                }
                idx++;
            }

            filter_env *= filt_decay_2x;
        }

        c->filter_env = filter_env;
        pos += rem;
    }

#if !defined(__ARM_FP) || (__ARM_FP == 0)
    if (fabsf(l_ic1) < SP1_DSP_DENORMAL_FLOOR) { l_ic1 = 0.0f; }
    if (fabsf(l_ic2) < SP1_DSP_DENORMAL_FLOOR) { l_ic2 = 0.0f; }
    if (fabsf(r_ic1) < SP1_DSP_DENORMAL_FLOOR) { r_ic1 = 0.0f; }
    if (fabsf(r_ic2) < SP1_DSP_DENORMAL_FLOOR) { r_ic2 = 0.0f; }
    if (fabsf(tone_z_l) < SP1_DSP_DENORMAL_FLOOR) { tone_z_l = 0.0f; }
    if (fabsf(tone_z_r) < SP1_DSP_DENORMAL_FLOOR) { tone_z_r = 0.0f; }
#endif
    c->svf_l.ic1eq = l_ic1;
    c->svf_l.ic2eq = l_ic2;
    c->svf_r.ic1eq = r_ic1;
    c->svf_r.ic2eq = r_ic2;
    c->prev_cl = prev_cl;
    c->prev_cr = prev_cr;
    c->have_prev = have_prev;
    c->amp_env = amp_env;
    c->filter_env = filter_env;
    c->in_attack = in_attack;
    c->active = active;
    st->tone_z = tone_z_l;
    *chord_tone_z_r = tone_z_r;
}

static SP1_DUB_NOINLINE void render_sub_segment(sp1_dub_sub_t *s,
                                                sp1_track_strip_t *st,
                                                const float *duck_buf,
                                                float *out_dry_l,
                                                float *out_dry_r,
                                                float *out_send_l,
                                                float *out_send_r,
                                                uint32_t start,
                                                uint32_t end) {
    if (!s->active || start >= end) {
        return;
    }

    uint32_t phase = s->phase;
    float cur_hz = s->current_freq_hz;
    const float target_hz = s->target_freq_hz;
    const float slide_coeff = s->slide_coeff;
    bool sliding = (fabsf(target_hz - cur_hz) > 0.02f);
    uint32_t phase_inc = sp1_hz_to_phase_inc(cur_hz);

    const float tri_mix = 0.45f * s->tone_param;
    const float sine_mix = 1.0f - tri_mix;
    const float drive = 1.0f + (1.20f * s->tone_param);
    const float amp_decay = s->amp_decay_coeff;
    const float duck_param = s->duck_param;
    const float vel_scale = s->velocity_gain * 0.78f;

    const float gain_l = st->level_gain * st->pan_l;
    const float gain_r = st->level_gain * st->pan_r;
    const float send_l = gain_l * st->delay_send;
    const float send_r = gain_r * st->delay_send;
    const bool has_send = (st->delay_send > 0.001f);
    const uint8_t tone_mode = st->tone_mode;
    const float tone_g = st->tone_g;
    float tone_z = st->tone_z;

    float hp_z = s->hp_z;
    float amp_env = s->amp_env;
    bool gate_open = s->gate_open;
    uint32_t gate_rem = s->gate_frames_rem;
    bool active = true;

    for (uint32_t i = start; i < end; ++i) {
        if (sliding) {
            cur_hz += slide_coeff * (target_hz - cur_hz);
            phase_inc = sp1_hz_to_phase_inc(cur_hz);
            if (fabsf(target_hz - cur_hz) <= 0.02f) {
                cur_hz = target_hz;
                phase_inc = sp1_hz_to_phase_inc(cur_hz);
                sliding = false;
            }
        }
        phase += phase_inc;

        const float raw = (sp1_sine_lut(phase) * sine_mix) +
                          (sp1_triangle_osc(phase + 0x40000000U) * tri_mix);
        const float sat = sp1_soft_clip(raw * drive);

        hp_z += 0.00456f * (sat - hp_z);
        const float hp = sat - hp_z;

        if (gate_open) {
            amp_env += 0.012f * (1.0f - amp_env);
            if (gate_rem > 0U) {
                gate_rem--;
                if (gate_rem == 0U) {
                    gate_open = false;
                }
            }
        } else {
            amp_env *= amp_decay;
            if (amp_env < SP1_DSP_ENV_FLOOR) {
                amp_env = 0.0f;
                active = false;
                break;
            }
        }

        const float duck = (duck_buf != NULL) ? duck_buf[i] : 0.0f;
        float out = hp * amp_env * vel_scale * (1.0f - (duck_param * duck));
        if (tone_mode != 0U) {
            tone_z += tone_g * (out - tone_z);
            out = (tone_mode == 1U) ? tone_z : (out - tone_z);
        }

        out_dry_l[i] += out * gain_l;
        out_dry_r[i] += out * gain_r;
        if (has_send) {
            out_send_l[i] += out * send_l;
            out_send_r[i] += out * send_r;
        }
    }

#if !defined(__ARM_FP) || (__ARM_FP == 0)
    if (fabsf(hp_z) < SP1_DSP_DENORMAL_FLOOR) { hp_z = 0.0f; }
    if (fabsf(tone_z) < SP1_DSP_DENORMAL_FLOOR) { tone_z = 0.0f; }
#endif
    s->phase = phase;
    s->current_freq_hz = cur_hz;
    s->hp_z = hp_z;
    s->amp_env = amp_env;
    s->gate_open = gate_open;
    s->gate_frames_rem = gate_rem;
    s->active = active;
    st->tone_z = tone_z;
}

static SP1_DUB_NOINLINE void render_perc_segment(sp1_dub_perc_t *p,
                                                 sp1_track_strip_t *st,
                                                 float *out_dry_l,
                                                 float *out_dry_r,
                                                 float *out_send_l,
                                                 float *out_send_r,
                                                 float *out_throw_l,
                                                 float *out_throw_r,
                                                 uint32_t start,
                                                 uint32_t end) {
    if (!p->active || start >= end) {
        return;
    }

    const float m = p->morph_param;
    const float w_rim = (m < 0.5f) ? (1.0f - (2.0f * m)) : 0.0f;
    const float w_shaker = (m > 0.5f) ? ((m - 0.5f) * 2.0f) : 0.0f;
    const float w_hat = 1.0f - w_rim - w_shaker;
    const bool use_rim = (w_rim > 0.001f);
    const bool use_hat = (w_hat > 0.001f);
    const bool use_svf = ((w_hat + w_shaker) > 0.001f);
    const float noise_weight = (0.45f * w_hat) + w_shaker;
    const float shaker_out_w = w_shaker * 1.15f;

    const float pitch_scale = 0.65f + (0.95f * p->pitch_param);
    const uint32_t inc_rim1 = sp1_hz_to_phase_inc(430.0f * pitch_scale);
    const uint32_t inc_rim2 = sp1_hz_to_phase_inc(1180.0f * pitch_scale);
    uint32_t pr1 = p->phase_rim1;
    uint32_t pr2 = p->phase_rim2;

    uint32_t ph0 = p->phase_hat[0];
    uint32_t ph1 = p->phase_hat[1];
    uint32_t ph2 = p->phase_hat[2];
    uint32_t ph3 = p->phase_hat[3];
    const uint32_t ih0 = p->inc_hat[0];
    const uint32_t ih1 = p->inc_hat[1];
    const uint32_t ih2 = p->inc_hat[2];
    const uint32_t ih3 = p->inc_hat[3];
    uint32_t rng = p->rng;

    float ic1 = p->svf.ic1eq;
    float ic2 = p->svf.ic2eq;
    const float a1 = p->svf.a1;
    const float a2 = p->svf.a2;
    const float a3 = p->svf.a3;
    const float k_svf = p->svf.k;

    float amp_env = p->amp_env;
    float rim_env = p->rim_env;
    const float amp_decay = p->amp_decay_coeff;
    const float rim_decay = p->rim_decay_coeff;
    const float vel_gain = p->velocity_gain;

    const float ch_gain = 0.65f * st->level_gain;
    const float gain_l = ch_gain * st->pan_l;
    const float gain_r = ch_gain * st->pan_r;
    const float send_l = gain_l * st->delay_send;
    const float send_r = gain_r * st->delay_send;
    const float throw_l = gain_l * (1.0f - st->delay_send);
    const float throw_r = gain_r * (1.0f - st->delay_send);
    const bool has_throw = (out_throw_l != NULL && out_throw_r != NULL);
    const uint8_t tone_mode = st->tone_mode;
    const float tone_g = st->tone_g;
    float tone_z = st->tone_z;
    bool active = true;

    for (uint32_t i = start; i < end; ++i) {
        float sig = 0.0f;

        if (use_rim && rim_env > SP1_DSP_ENV_FLOOR) {
            pr1 += inc_rim1;
            pr2 += inc_rim2;
            const float rim = (sp1_sine_lut(pr1) * 0.65f) + (sp1_sine_lut(pr2) * 0.45f);
            sig += rim * rim_env * w_rim;
            rim_env *= rim_decay;
        } else {
            rim_env = 0.0f;
        }

        if (use_svf) {
            float metal = 0.0f;
            if (use_hat) {
                ph0 += ih0; ph1 += ih1; ph2 += ih2; ph3 += ih3;
                const uint32_t xor_acc = ((ph0 ^ ph1 ^ ph2 ^ ph3) >> 31U);
                metal = (xor_acc != 0U) ? 0.55f : -0.55f;
            }
            const float n = sp1_xorshift32_noise(&rng);
            const float v0 = (metal * w_hat) + (n * noise_weight);
            const float v3 = v0 - ic2;
            const float v1 = (a1 * ic1) + (a2 * v3);
            const float v2 = ic2 + (a2 * ic1) + (a3 * v3);
            ic1 = (2.0f * v1) - ic1;
            ic2 = (2.0f * v2) - ic2;
            const float hp = v0 - (k_svf * v1) - v2;
            sig += ((hp * w_hat) + (v1 * shaker_out_w)) * amp_env;
        }

        float out = sp1_soft_clip(sig * vel_gain);
        if (tone_mode != 0U) {
            tone_z += tone_g * (out - tone_z);
            out = (tone_mode == 1U) ? tone_z : (out - tone_z);
        }

        out_dry_l[i] += out * gain_l;
        out_dry_r[i] += out * gain_r;
        out_send_l[i] += out * send_l;
        out_send_r[i] += out * send_r;
        if (has_throw) {
            out_throw_l[i] += out * throw_l;
            out_throw_r[i] += out * throw_r;
        }

        amp_env *= amp_decay;
        if (amp_env < SP1_DSP_ENV_FLOOR && rim_env < SP1_DSP_ENV_FLOOR) {
            amp_env = 0.0f;
            rim_env = 0.0f;
            active = false;
            break;
        }
    }

#if !defined(__ARM_FP) || (__ARM_FP == 0)
    if (fabsf(ic1) < SP1_DSP_DENORMAL_FLOOR) { ic1 = 0.0f; }
    if (fabsf(ic2) < SP1_DSP_DENORMAL_FLOOR) { ic2 = 0.0f; }
    if (fabsf(tone_z) < SP1_DSP_DENORMAL_FLOOR) { tone_z = 0.0f; }
#endif
    p->phase_rim1 = pr1;
    p->phase_rim2 = pr2;
    p->phase_hat[0] = ph0; p->phase_hat[1] = ph1;
    p->phase_hat[2] = ph2; p->phase_hat[3] = ph3;
    p->rng = rng;
    p->svf.ic1eq = ic1;
    p->svf.ic2eq = ic2;
    p->amp_env = amp_env;
    p->rim_env = rim_env;
    p->active = active;
    st->tone_z = tone_z;
}

static SP1_DUB_NOINLINE void render_surface_block(sp1_dub_surface_t *sf,
                                                  float *out_dry_l,
                                                  float *out_dry_r,
                                                  float *out_send_l,
                                                  float *out_send_r,
                                                  uint32_t num_frames) {
    const float level = sf->level;
    if (level <= 0.005f) {
        return;
    }

    uint32_t rng = sf->rng;
    float hiss_lp = sf->hiss_lp_z;
    float hiss_hp = sf->hiss_hp_z;
    float crack_lp = sf->crackle_lp_z;
    float crack_hp = sf->crackle_hp_z;

    const float hiss_gain = 0.004f + (0.032f * level);
    /* Threshold scaled for 12 kHz (4x fewer draws/sec -> same crackle rate) */
    const float thresh = 0.9968f - (0.0048f * level);
    const float pos_imp = 0.65f * level;
    const float neg_imp = -0.45f * level;
    const float init_hiss = (hiss_lp - hiss_hp) * hiss_gain;
    const float init_crack = (crack_lp - crack_hp) * 0.35f;
    float prev_l = init_hiss + init_crack;
    float prev_r = (init_hiss * 0.92f) - (init_crack * 0.85f);

    /* Band-limited tape hiss (~300 Hz..4.5 kHz) & vinyl crackle clocked at 12 kHz (4x) */
    uint32_t n = 0U;
    while (n < num_frames) {
        const float x = sp1_xorshift32_noise(&rng);

        hiss_lp += 0.65f * (x - hiss_lp);
        hiss_hp += 0.14f * (hiss_lp - hiss_hp);
        const float hiss = (hiss_lp - hiss_hp) * hiss_gain;

        float imp = 0.0f;
        if (x > thresh) {
            imp = pos_imp;
        } else if (x < -thresh) {
            imp = neg_imp;
        }
        crack_lp += 0.72f * (imp - crack_lp);
        crack_hp += 0.38f * (crack_lp - crack_hp);
        const float crack = (crack_lp - crack_hp) * 0.35f;
        /* Subtle stereo decorrelation: invert crackle polarity on R for wide headphone image */
        const float curr_l = hiss + crack;
        const float curr_r = (hiss * 0.92f) - (crack * 0.85f);

        uint32_t step_n = num_frames - n;
        if (step_n > 4U) {
            step_n = 4U;
        }
        const float dsl = (curr_l - prev_l) * 0.25f;
        const float dsr = (curr_r - prev_r) * 0.25f;
        float sl = prev_l;
        float sr = prev_r;
        for (uint32_t k = 0U; k < step_n; ++k) {
            sl += dsl;
            sr += dsr;
            const uint32_t idx = n + k;
            out_dry_l[idx] += sl * 0.65f;
            out_dry_r[idx] += sr * 0.65f;
            out_send_l[idx] += sl * 0.35f;
            out_send_r[idx] += sr * 0.35f;
        }
        prev_l = curr_l;
        prev_r = curr_r;
        n += step_n;
    }

#if !defined(__ARM_FP) || (__ARM_FP == 0)
    if (fabsf(hiss_lp) < SP1_DSP_DENORMAL_FLOOR) { hiss_lp = 0.0f; }
    if (fabsf(hiss_hp) < SP1_DSP_DENORMAL_FLOOR) { hiss_hp = 0.0f; }
    if (fabsf(crack_lp) < SP1_DSP_DENORMAL_FLOOR) { crack_lp = 0.0f; }
    if (fabsf(crack_hp) < SP1_DSP_DENORMAL_FLOOR) { crack_hp = 0.0f; }
#endif
    sf->rng = rng;
    sf->hiss_lp_z = hiss_lp;
    sf->hiss_hp_z = hiss_hp;
    sf->crackle_lp_z = crack_lp;
    sf->crackle_hp_z = crack_hp;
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

    /* Fused 32-bit word zeroing avoids slow byte-wise libc memset on Cortex-M4F (~17k cyc saved). */
    if (out_throw_l != NULL && out_throw_r != NULL && out_duck_env != NULL) {
        for (uint32_t i = 0U; i < num_frames; ++i) {
            out_dry_l[i] = 0.0f;
            out_dry_r[i] = 0.0f;
            out_send_l[i] = 0.0f;
            out_send_r[i] = 0.0f;
            out_throw_l[i] = 0.0f;
            out_throw_r[i] = 0.0f;
            out_duck_env[i] = 0.0f;
        }
    } else {
        for (uint32_t i = 0U; i < num_frames; ++i) {
            out_dry_l[i] = 0.0f;
            out_dry_r[i] = 0.0f;
            out_send_l[i] = 0.0f;
            out_send_r[i] = 0.0f;
        }
        if (out_throw_l != NULL) {
            for (uint32_t i = 0U; i < num_frames; ++i) { out_throw_l[i] = 0.0f; }
        }
        if (out_throw_r != NULL) {
            for (uint32_t i = 0U; i < num_frames; ++i) { out_throw_r[i] = 0.0f; }
        }
        if (out_duck_env != NULL) {
            for (uint32_t i = 0U; i < num_frames; ++i) { out_duck_env[i] = 0.0f; }
        }
    }

    const bool any_voice = (num_triggers > 0U) ||
                           synth->kick.active ||
                           synth->kick.duck_target > 0.0f ||
                           synth->kick.duck_env > SP1_DSP_ENV_FLOOR ||
                           synth->chord.active ||
                           synth->sub.active ||
                           synth->perc.active;

    if (any_voice) {
        uint32_t trig_idx = 0U;
        uint32_t cursor = 0U;

        while (cursor < num_frames) {
            while (triggers != NULL && trig_idx < num_triggers &&
                   triggers[trig_idx].block_offset <= cursor) {
                dispatch_trigger(synth, &triggers[trig_idx]);
                trig_idx++;
            }

            uint32_t seg_end = num_frames;
            if (triggers != NULL && trig_idx < num_triggers) {
                const uint32_t next_off = (uint32_t)triggers[trig_idx].block_offset;
                if (next_off < seg_end) {
                    seg_end = next_off;
                }
            }

            if (seg_end > cursor) {
                if (out_duck_env != NULL) {
                    if (synth->kick.active ||
                        synth->kick.duck_target > 0.0f ||
                        synth->kick.duck_env > SP1_DSP_ENV_FLOOR) {
                        render_kick_segment(&synth->kick, &synth->strips[SP1_DUB_TRACK_KICK],
                                            out_dry_l, out_dry_r, out_send_l, out_send_r,
                                            out_duck_env, cursor, seg_end);
                    }
                    if (synth->chord.active) {
                        render_chord_segment(&synth->chord, &synth->strips[SP1_DUB_TRACK_CHORD],
                                             &synth->chord_tone_z_r, out_duck_env,
                                             out_dry_l, out_dry_r, out_send_l, out_send_r,
                                             out_throw_l, out_throw_r, cursor, seg_end);
                    }
                    if (synth->sub.active) {
                        render_sub_segment(&synth->sub, &synth->strips[SP1_DUB_TRACK_SUB],
                                           out_duck_env,
                                           out_dry_l, out_dry_r, out_send_l, out_send_r,
                                           cursor, seg_end);
                    }
                    if (synth->perc.active) {
                        render_perc_segment(&synth->perc, &synth->strips[SP1_DUB_TRACK_PERC],
                                            out_dry_l, out_dry_r, out_send_l, out_send_r,
                                            out_throw_l, out_throw_r, cursor, seg_end);
                    }
                } else {
                    /* Fallback when caller passes out_duck_env == NULL: tile in 64-frame chunks */
                    float local_duck[64];
                    uint32_t pos = cursor;
                    while (pos < seg_end) {
                        uint32_t chunk = seg_end - pos;
                        if (chunk > 64U) {
                            chunk = 64U;
                        }
                        memset(local_duck, 0, (size_t)chunk * sizeof(float));
                        if (synth->kick.active ||
                            synth->kick.duck_target > 0.0f ||
                            synth->kick.duck_env > SP1_DSP_ENV_FLOOR) {
                            render_kick_segment(&synth->kick, &synth->strips[SP1_DUB_TRACK_KICK],
                                                out_dry_l + pos, out_dry_r + pos,
                                                out_send_l + pos, out_send_r + pos,
                                                local_duck, 0U, chunk);
                        }
                        if (synth->chord.active) {
                            render_chord_segment(&synth->chord, &synth->strips[SP1_DUB_TRACK_CHORD],
                                                 &synth->chord_tone_z_r, local_duck,
                                                 out_dry_l + pos, out_dry_r + pos,
                                                 out_send_l + pos, out_send_r + pos,
                                                 (out_throw_l != NULL) ? (out_throw_l + pos) : NULL,
                                                 (out_throw_r != NULL) ? (out_throw_r + pos) : NULL,
                                                 0U, chunk);
                        }
                        if (synth->sub.active) {
                            render_sub_segment(&synth->sub, &synth->strips[SP1_DUB_TRACK_SUB],
                                               local_duck,
                                               out_dry_l + pos, out_dry_r + pos,
                                               out_send_l + pos, out_send_r + pos,
                                               0U, chunk);
                        }
                        if (synth->perc.active) {
                            render_perc_segment(&synth->perc, &synth->strips[SP1_DUB_TRACK_PERC],
                                                out_dry_l + pos, out_dry_r + pos,
                                                out_send_l + pos, out_send_r + pos,
                                                (out_throw_l != NULL) ? (out_throw_l + pos) : NULL,
                                                (out_throw_r != NULL) ? (out_throw_r + pos) : NULL,
                                                0U, chunk);
                        }
                        pos += chunk;
                    }
                }
                cursor = seg_end;
            }
        }
    }

    if (synth->surface.level > 0.005f) {
        render_surface_block(&synth->surface, out_dry_l, out_dry_r,
                             out_send_l, out_send_r, num_frames);
    }
}
