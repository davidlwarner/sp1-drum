#include "dsp/hiphop_voices.h"

#include <math.h>
#include <string.h>

#define SP1_HH_TWO_PI               6.2831853f
#define SP1_HH_TREM_INC             313174U   /* ~3.5 Hz Rhodes tremolo @ 48 kHz */
#define SP1_HH_TONE_DEADZONE_LOW    0.45f
#define SP1_HH_TONE_DEADZONE_HIGH   0.55f

static const int8_t k_hh_voicings[SP1_HH_VOICING_COUNT][SP1_HH_CHORD_NOTES] = {
    { 0, 3,  7, 14 }, /* SP1_HH_VOICING_MIN9 */
    { 0, 4,  7, 14 }, /* SP1_HH_VOICING_MAJ9 */
    { 0, 4, 10, 14 }, /* SP1_HH_VOICING_DOM9 */
    { 0, 3,  7, 10 }, /* SP1_HH_VOICING_MIN7 */
    { 0, 4,  7, 11 }, /* SP1_HH_VOICING_MAJ7 */
    { 0, 5,  7, 12 }  /* SP1_HH_VOICING_SUS4 */
};

/* Slight analog detune multipliers across the 4 chord voices */
static const float k_hh_chord_detune[SP1_HH_CHORD_NOTES] = {
    0.9985f, 1.0012f, 0.9992f, 1.0018f
};

/* Default voice parameters per kit: [kit][track][param 0..3] */
static const float k_hh_kit_params[SP1_HH_NUM_KITS][SP1_HH_NUM_TRACKS][SP1_HH_NUM_VOICE_PARAMS] = {
    /* Kit 0: 90s Boom-Bap (punchy MPC kick, crisp crack snare, tight dusty hat, warm Rhodes) */
    {
        { 0.18f, 0.44f, 0.72f, 0.42f }, /* Kick: tight boom-bap knock */
        { 0.48f, 0.38f, 0.75f, 0.15f }, /* Snare: crisp boom-bap crack */
        { 0.52f, 0.24f, 0.15f, 0.58f }, /* Hat: dusty closed hat */
        { 0.46f, 0.58f, 0.45f, 0.35f }  /* Chords: warm Rhodes + root bass */
    },
    /* Kit 1: Dilla Donuts (dusty round kick, lazy rim/snare, swung loose hat, soulful Rhodes) */
    {
        { 0.30f, 0.36f, 0.55f, 0.52f },
        { 0.40f, 0.32f, 0.62f, 0.42f },
        { 0.45f, 0.34f, 0.35f, 0.50f },
        { 0.42f, 0.68f, 0.55f, 0.48f }
    },
    /* Kit 2: Midnight Lo-Fi (muted warm kick, woody rimshot, soft shaker, dark Tape Brass/Rhodes) */
    {
        { 0.25f, 0.32f, 0.38f, 0.30f },
        { 0.60f, 0.26f, 0.45f, 0.88f }, /* Woody rimshot */
        { 0.58f, 0.42f, 0.85f, 0.44f }, /* Soft lo-fi shaker */
        { 0.36f, 0.76f, 0.60f, 0.40f }
    },
    /* Kit 3: Dusty 808 Soul (deep sustained 808 boom, clap-snare crunch, crisp hat, Wurlitzer) */
    {
        { 0.88f, 0.26f, 0.48f, 0.62f }, /* Deep 808 boom */
        { 0.54f, 0.44f, 0.78f, 0.52f }, /* Clap-crunch snare */
        { 0.66f, 0.22f, 0.10f, 0.68f },
        { 0.56f, 0.54f, 0.22f, 0.64f }  /* Lighter chord bass so 808 owns low end */
    }
};

static const sp1_hh_chord_engine_t k_hh_kit_engine[SP1_HH_NUM_KITS] = {
    SP1_HH_ENGINE_RHODES,
    SP1_HH_ENGINE_RHODES,
    SP1_HH_ENGINE_TAPE_BRASS,
    SP1_HH_ENGINE_WURLI
};

/* Flash-resident MIDI note [0..127] -> Hz LUT (512 B .rodata, 0 B SRAM).
 * Eliminates runtime powf() calls inside the 48 kHz audio render loop. */
static const float k_hh_midi_hz_lut[128] = {
       8.17580f,    8.66196f,    9.17702f,    9.72272f,   10.30086f,   10.91338f,   11.56233f,   12.24986f,
      12.97827f,   13.75000f,   14.56762f,   15.43385f,   16.35160f,   17.32391f,   18.35405f,   19.44544f,
      20.60172f,   21.82676f,   23.12465f,   24.49971f,   25.95654f,   27.50000f,   29.13524f,   30.86771f,
      32.70320f,   34.64783f,   36.70810f,   38.89087f,   41.20344f,   43.65353f,   46.24930f,   48.99943f,
      51.91309f,   55.00000f,   58.27047f,   61.73541f,   65.40639f,   69.29566f,   73.41619f,   77.78175f,
      82.40689f,   87.30706f,   92.49861f,   97.99886f,  103.82617f,  110.00000f,  116.54094f,  123.47083f,
     130.81278f,  138.59132f,  146.83238f,  155.56349f,  164.81378f,  174.61412f,  184.99721f,  195.99772f,
     207.65235f,  220.00000f,  233.08188f,  246.94165f,  261.62557f,  277.18263f,  293.66477f,  311.12698f,
     329.62756f,  349.22823f,  369.99442f,  391.99544f,  415.30470f,  440.00000f,  466.16376f,  493.88330f,
     523.25113f,  554.36526f,  587.32954f,  622.25397f,  659.25511f,  698.45646f,  739.98885f,  783.99087f,
     830.60940f,  880.00000f,  932.32752f,  987.76660f, 1046.50226f, 1108.73052f, 1174.65907f, 1244.50793f,
    1318.51023f, 1396.91293f, 1479.97769f, 1567.98174f, 1661.21879f, 1760.00000f, 1864.65505f, 1975.53321f,
    2093.00452f, 2217.46105f, 2349.31814f, 2489.01587f, 2637.02046f, 2793.82585f, 2959.95538f, 3135.96349f,
    3322.43758f, 3520.00000f, 3729.31009f, 3951.06641f, 4186.00904f, 4434.92210f, 4698.63629f, 4978.03174f,
    5274.04091f, 5587.65170f, 5919.91076f, 6271.92698f, 6644.87516f, 7040.00000f, 7458.62018f, 7902.13282f,
    8372.01809f, 8869.84419f, 9397.27257f, 9956.06348f,10548.08182f,11175.30341f,11839.82153f,12543.85395f
};

static inline float hh_v_clampf(float x, float lo, float hi) {
    if (x < lo) {
        return lo;
    }
    if (x > hi) {
        return hi;
    }
    return x;
}

static inline float hh_midi_to_hz(int midi_note) {
    if (midi_note < 0) {
        midi_note = 0;
    } else if (midi_note > 127) {
        midi_note = 127;
    }
    return k_hh_midi_hz_lut[midi_note];
}

static inline void hh_svf_copy_coeffs(sp1_svf_t *dst, const sp1_svf_t *src) {
    dst->a1 = src->a1;
    dst->a2 = src->a2;
    dst->a3 = src->a3;
    dst->k = src->k;
}

static inline float hh_decay_coeff(float decay_ms) {
    if (decay_ms < 2.0f) {
        decay_ms = 2.0f;
    }
    /* -60 dB (e^-6.907755) over decay_ms at 48 kHz */
    return expf(-6.907755f / (decay_ms * 48.0f));
}

static void hh_update_kick_params(sp1_hh_synth_t *s) {
    const float *p = s->voice_params[SP1_HH_TRACK_KICK];
    sp1_hh_kick_t *k = &s->kick;
    k->morph_808 = p[0];
    k->base_hz = 34.0f + p[1] * 42.0f; /* 34..76 Hz */
    k->knock_amt = 0.15f + p[2] * 0.85f;
    k->pitch_drop_hz = 65.0f + p[2] * 185.0f;
    k->drive = 1.0f + p[3] * 2.2f;

    /* Tight MPC kick (~140..240 ms) morphing smoothly to sustained 808 (~550..920 ms) */
    const float decay_ms = 140.0f + k->morph_808 * 760.0f;
    k->amp_decay_coeff = hh_decay_coeff(decay_ms);
    k->pitch_decay_coeff = hh_decay_coeff(18.0f + (1.0f - k->morph_808) * 26.0f);
    k->knock_decay_coeff = hh_decay_coeff(8.0f);

    const float bpm = hh_v_clampf(s->bpm, 60.0f, 160.0f);
    const float duck_ms = (60000.0f / bpm) * 0.36f;
    k->duck_release_coeff = hh_decay_coeff(duck_ms);
}

static void hh_update_snare_params(sp1_hh_synth_t *s) {
    const float *p = s->voice_params[SP1_HH_TRACK_SNARE];
    sp1_hh_snare_t *sn = &s->snare;
    const float body_hz = 135.0f + p[0] * 185.0f;
    sn->body_inc = sp1_hz_to_phase_inc(body_hz);
    sn->rim_inc = sp1_hz_to_phase_inc(420.0f + p[0] * 460.0f);

    const float dec_ms = 75.0f + p[1] * 270.0f;
    sn->body_decay = hh_decay_coeff(dec_ms * 0.55f);
    sn->noise_decay = hh_decay_coeff(dec_ms);
    sn->rim_decay = hh_decay_coeff(32.0f + p[1] * 45.0f);
    sn->snap = 0.20f + p[2] * 0.80f;
    sn->morph = p[3];

    const float noise_fc = 950.0f + p[2] * 2800.0f;
    sp1_svf_set_params(&sn->noise_svf, noise_fc, 0.9f + p[2] * 0.7f);
}

static void hh_update_hat_params(sp1_hh_synth_t *s) {
    const float *p = s->voice_params[SP1_HH_TRACK_HAT];
    sp1_hh_hat_t *h = &s->hat;
    static const float ratios[SP1_HH_HAT_OSCS] = { 1.0f, 1.342f, 1.618f, 2.173f };
    const float base = 240.0f + p[0] * 380.0f;
    for (uint32_t i = 0U; i < SP1_HH_HAT_OSCS; ++i) {
        h->osc_inc[i] = sp1_hz_to_phase_inc(base * ratios[i]);
    }
    const float dec_ms = 24.0f + p[1] * 280.0f;
    h->decay_coeff = hh_decay_coeff(dec_ms);
    h->morph = p[2];

    const float fc = 2600.0f + p[3] * 6800.0f;
    sp1_svf_set_params(&h->svf, fc, 1.1f + (1.0f - p[2]) * 0.8f);
}

static void hh_update_chord_params(sp1_hh_synth_t *s) {
    const float *p = s->voice_params[SP1_HH_TRACK_CHORD];
    sp1_hh_chord_t *c = &s->chord;
    c->cutoff_hz = 320.0f * powf(24.0f, p[0]); /* ~320 Hz .. 7680 Hz */
    c->env_depth_hz = 400.0f + p[0] * 2400.0f;
    c->q = 0.75f + p[3] * 1.1f;
    c->root_bass_level = p[2];
    c->warmth = p[3];

    const float dec_ms = 280.0f + p[1] * 1650.0f;
    c->amp_decay = hh_decay_coeff(dec_ms);
    c->bass_decay = hh_decay_coeff(dec_ms * 0.92f);
    c->tine_decay = hh_decay_coeff(48.0f + p[1] * 90.0f);
    c->filt_decay = hh_decay_coeff(160.0f + p[1] * 480.0f);
    c->attack_rate = (c->engine == SP1_HH_ENGINE_TAPE_BRASS) ? 0.0018f : 0.018f;

    sp1_svf_set_params(&c->svf_l, c->cutoff_hz, c->q);
    hh_svf_copy_coeffs(&c->svf_r, &c->svf_l);
}

void sp1_hh_voices_get_kit_params(uint8_t kit_index,
                                  float out_params[SP1_HH_NUM_TRACKS][SP1_HH_NUM_VOICE_PARAMS]) {
    if (out_params == NULL) {
        return;
    }
    if (kit_index >= SP1_HH_NUM_KITS) {
        kit_index = 0U;
    }
    memcpy(out_params, k_hh_kit_params[kit_index], sizeof(k_hh_kit_params[0]));
}

void sp1_hh_voices_init(sp1_hh_synth_t *synth) {
    if (synth == NULL) {
        return;
    }
    memset(synth, 0, sizeof(*synth));
    synth->bpm = 90.0f;
    synth->rng_state = 0xD111A303U;
    synth->chord.engine = SP1_HH_ENGINE_RHODES;
    synth->chord.voicing = SP1_HH_VOICING_MIN9;
    synth->chord.root_midi = 48U; /* C3 */
    synth->chord.stereo_spread = 0.55f;

    /* Sensible default track mix */
    sp1_hh_voices_set_track_mix(synth, SP1_HH_TRACK_KICK,  0.90f, 0.50f, 0.00f, 0.50f, 0.00f);
    sp1_hh_voices_set_track_mix(synth, SP1_HH_TRACK_SNARE, 0.84f, 0.48f, 0.24f, 0.50f, 0.15f);
    sp1_hh_voices_set_track_mix(synth, SP1_HH_TRACK_HAT,   0.62f, 0.58f, 0.18f, 0.52f, 0.22f);
    sp1_hh_voices_set_track_mix(synth, SP1_HH_TRACK_CHORD, 0.78f, 0.50f, 0.36f, 0.46f, 0.55f);

    sp1_hh_voices_load_kit(synth, 0U);
}

void sp1_hh_voices_load_kit(sp1_hh_synth_t *synth, uint8_t kit_index) {
    if (synth == NULL) {
        return;
    }
    if (kit_index >= SP1_HH_NUM_KITS) {
        kit_index = 0U;
    }
    synth->active_kit = kit_index;
    sp1_hh_voices_get_kit_params(kit_index, synth->voice_params);
    synth->chord.engine = k_hh_kit_engine[kit_index];
    hh_update_kick_params(synth);
    hh_update_snare_params(synth);
    hh_update_hat_params(synth);
    hh_update_chord_params(synth);
}

void sp1_hh_voices_set_bpm(sp1_hh_synth_t *synth, float bpm) {
    if (synth == NULL) {
        return;
    }
    synth->bpm = hh_v_clampf(bpm, 60.0f, 160.0f);
    hh_update_kick_params(synth);
}

void sp1_hh_voices_set_voice_param(sp1_hh_synth_t *synth,
                                   uint8_t track,
                                   uint8_t param_idx,
                                   float value_0_to_1) {
    if (synth == NULL || track >= SP1_HH_NUM_TRACKS || param_idx >= SP1_HH_NUM_VOICE_PARAMS) {
        return;
    }
    synth->voice_params[track][param_idx] = hh_v_clampf(value_0_to_1, 0.0f, 1.0f);
    switch (track) {
        case SP1_HH_TRACK_KICK:  hh_update_kick_params(synth);  break;
        case SP1_HH_TRACK_SNARE: hh_update_snare_params(synth); break;
        case SP1_HH_TRACK_HAT:   hh_update_hat_params(synth);   break;
        case SP1_HH_TRACK_CHORD: hh_update_chord_params(synth); break;
        default: break;
    }
}

void sp1_hh_voices_set_chord_config(sp1_hh_synth_t *synth,
                                    sp1_hh_chord_engine_t engine,
                                    float root_bass_level,
                                    float stereo_spread) {
    if (synth == NULL) {
        return;
    }
    if (engine < SP1_HH_ENGINE_COUNT) {
        synth->chord.engine = engine;
    }
    synth->voice_params[SP1_HH_TRACK_CHORD][2] = hh_v_clampf(root_bass_level, 0.0f, 1.0f);
    synth->chord.stereo_spread = hh_v_clampf(stereo_spread, 0.0f, 1.0f);
    hh_update_chord_params(synth);
}

void sp1_hh_voices_set_track_mix(sp1_hh_synth_t *synth,
                                 uint8_t track,
                                 float level,
                                 float pan_0_to_1,
                                 float echo_send,
                                 float tone_0_to_1,
                                 float duck_depth) {
    if (synth == NULL || track >= SP1_HH_NUM_TRACKS) {
        return;
    }
    sp1_hh_strip_t *st = &synth->strip[track];
    st->level = hh_v_clampf(level, 0.0f, 1.25f);
    const float pan = hh_v_clampf(pan_0_to_1, 0.0f, 1.0f);
    /* Constant-power pan approximation */
    st->pan_l = cosf(pan * 1.5707963f);
    st->pan_r = sinf(pan * 1.5707963f);
    st->echo_send = hh_v_clampf(echo_send, 0.0f, 1.0f);
    st->tone = hh_v_clampf(tone_0_to_1, 0.0f, 1.0f);
    st->duck_depth = hh_v_clampf(duck_depth, 0.0f, 1.0f);

    if (st->tone < SP1_HH_TONE_DEADZONE_LOW) {
        const float norm = st->tone * 2.2222222f;
        const float fc = 320.0f * powf(36.0f, norm);
        const float g = tanf(3.14159265f * fc * SP1_DSP_INV_FS_HZ);
        st->tone_g = g / (1.0f + g);
    } else if (st->tone > SP1_HH_TONE_DEADZONE_HIGH) {
        const float norm = (st->tone - SP1_HH_TONE_DEADZONE_HIGH) * 2.2222222f;
        const float fc = 70.0f * powf(48.0f, norm);
        const float g = tanf(3.14159265f * fc * SP1_DSP_INV_FS_HZ);
        st->tone_g = g / (1.0f + g);
    } else {
        st->tone_g = 0.0f;
    }
}

void sp1_hh_voices_trigger_track(sp1_hh_synth_t *synth,
                                 uint8_t track,
                                 uint8_t midi_note,
                                 uint8_t voicing_or_step,
                                 float velocity,
                                 bool accent) {
    if (synth == NULL || track >= SP1_HH_NUM_TRACKS) {
        return;
    }
    const float vel = hh_v_clampf(velocity * (accent ? 1.15f : 1.0f), 0.08f, 1.25f);

    if (track == SP1_HH_TRACK_KICK) {
        sp1_hh_kick_t *k = &synth->kick;
        k->phase = 0U;
        k->amp_env = 1.0f;
        k->pitch_env = 1.0f;
        k->knock_env = 1.0f;
        k->duck_env = hh_v_clampf(vel, 0.35f, 1.0f);
        k->velocity = vel;
        k->active = true;
    } else if (track == SP1_HH_TRACK_SNARE) {
        sp1_hh_snare_t *sn = &synth->snare;
        sn->body_phase = 0U;
        sn->rim_phase = 0U;
        sn->body_env = 1.0f;
        sn->noise_env = 1.0f;
        sn->clap_env = 1.0f;
        sn->rim_env = 1.0f;
        sn->clap_timer = 0U;
        sn->clap_bursts = 3U;
        sn->velocity = vel;
        sn->active = true;
    } else if (track == SP1_HH_TRACK_HAT) {
        sp1_hh_hat_t *h = &synth->hat;
        h->amp_env = 1.0f;
        h->attack_env = (h->morph > 0.5f) ? 0.0f : 1.0f; /* Shaker swells gently */
        h->velocity = vel;
        h->active = true;
    } else if (track == SP1_HH_TRACK_CHORD) {
        sp1_hh_chord_t *c = &synth->chord;
        const uint8_t root = (midi_note >= 36U && midi_note <= 84U) ? midi_note : 48U;
        const sp1_hh_voicing_t v = (voicing_or_step < SP1_HH_VOICING_COUNT)
                                       ? (sp1_hh_voicing_t)voicing_or_step
                                       : SP1_HH_VOICING_MIN9;
        c->root_midi = root;
        c->voicing = v;
        c->velocity = vel;
        c->filt_env = 1.0f;

        /* Subtle human piano strum stagger: 0, ~5 ms, ~10 ms, ~15 ms scaled by accent */
        const uint16_t strum_step = accent ? 260U : 160U;
        c->note_attacking = 0U;
        for (uint32_t n = 0U; n < SP1_HH_CHORD_NOTES; ++n) {
            const int note_num = (int)root + (int)k_hh_voicings[v][n];
            const float hz = hh_midi_to_hz(note_num) * k_hh_chord_detune[n];
            c->inc[n] = sp1_hz_to_phase_inc(hz);
            c->strum_wait[n] = (uint16_t)(n * strum_step);
            if (n == 0U) {
                c->note_env[n] = 0.05f;
                c->tine_env[n] = 1.0f;
                c->note_attacking |= 1U;
            } else {
                c->note_env[n] = 0.0f;
                c->tine_env[n] = 0.0f;
            }
        }

        /* -1 octave warm root bass layer (clamped to warm C1..B2 range 36..55) */
        int bass_midi = (int)root - 12;
        while (bass_midi < 36) {
            bass_midi += 12;
        }
        while (bass_midi > 55) {
            bass_midi -= 12;
        }
        c->bass_inc = sp1_hz_to_phase_inc(hh_midi_to_hz(bass_midi));
        c->bass_env = 1.0f;
        c->active = true;
    }
}

static inline float hh_process_strip_tone_ch(const sp1_hh_strip_t *st, float *z, float x) {
    if (st->tone >= SP1_HH_TONE_DEADZONE_LOW && st->tone <= SP1_HH_TONE_DEADZONE_HIGH) {
        return x;
    }
    const float v = (x - *z) * st->tone_g;
    const float lp = v + *z;
    *z = lp + v;
    if (fabsf(*z) < SP1_DSP_DENORMAL_FLOOR) {
        *z = 0.0f;
    }
    return (st->tone < SP1_HH_TONE_DEADZONE_LOW) ? lp : (x - lp);
}

static inline float hh_process_strip_tone(sp1_hh_strip_t *st, float x) {
    return hh_process_strip_tone_ch(st, &st->tone_z, x);
}

void sp1_hh_voices_render_block(sp1_hh_synth_t *synth,
                                const sp1_seq_trigger_event_t *triggers,
                                uint32_t trigger_count,
                                float *dry_l,
                                float *dry_r,
                                float *send_l,
                                float *send_r,
                                float *throw_l,
                                float *throw_r,
                                float *kick_duck_env,
                                uint32_t num_frames) {
    if (synth == NULL || dry_l == NULL || dry_r == NULL || num_frames == 0U) {
        return;
    }

    uint32_t trig_idx = 0U;
    sp1_hh_kick_t *k = &synth->kick;
    sp1_hh_snare_t *sn = &synth->snare;
    sp1_hh_hat_t *h = &synth->hat;
    sp1_hh_chord_t *c = &synth->chord;

    for (uint32_t i = 0U; i < num_frames; ++i) {
        /* Fire any sample-accurate triggers scheduled for this intra-block offset */
        while (trig_idx < trigger_count && triggers != NULL && triggers[trig_idx].block_offset <= i) {
            const sp1_seq_trigger_event_t *ev = &triggers[trig_idx];
            sp1_hh_voices_trigger_track(synth,
                                        ev->track,
                                        ev->midi_note,
                                        ev->step_index,
                                        (float)ev->velocity * SP1_DSP_INV_127,
                                        ev->accent);
            trig_idx++;
        }

        /* ── Track 1: Dusty Kick / 808 Boom ─────────────────────────────── */
        float kick_out = 0.0f;
        if (k->active) {
            const float inst_hz = k->base_hz + k->pitch_drop_hz * k->pitch_env;
            k->phase += sp1_hz_to_phase_inc(inst_hz);
            const float sine = sp1_sine_lut(k->phase);
            const float tri = sp1_triangle_osc(k->phase);
            /* Blend warm triangle harmonic on 808 sustain for small-speaker translation */
            float body = sine + tri * (0.12f + k->morph_808 * 0.22f);

            /* Transient dusty knock (band-limited click) */
            const float knock_n = sp1_xorshift32_noise(&synth->rng_state);
            const float knock = knock_n * k->knock_env * k->knock_amt * 0.35f;

            float sig = sp1_soft_clip((body * k->amp_env + knock) * k->drive);
            /* Warm low-pass rolloff for dusty vinyl thump */
            k->lp_z += (sig - k->lp_z) * (0.28f + (1.0f - k->morph_808) * 0.34f);
            kick_out = k->lp_z * k->velocity * 0.85f;

            k->amp_env *= k->amp_decay_coeff;
            k->pitch_env *= k->pitch_decay_coeff;
            k->knock_env *= k->knock_decay_coeff;
            if (k->amp_env < SP1_DSP_ENV_FLOOR) {
                k->amp_env = 0.0f;
                k->active = false;
            }
        }
        k->duck_env *= k->duck_release_coeff;
        if (k->duck_env < SP1_DSP_ENV_FLOOR) {
            k->duck_env = 0.0f;
        }
        if (kick_duck_env != NULL) {
            kick_duck_env[i] = k->duck_env;
        }

        /* ── Track 2: Boom-Bap Snare / Clap / Woody Rim ─────────────────── */
        float snare_out = 0.0f;
        if (sn->active) {
            sn->body_phase += sn->body_inc;
            sn->rim_phase += sn->rim_inc;

            const float body = sp1_sine_lut(sn->body_phase) * sn->body_env;
            const float rim = (sp1_sine_lut(sn->rim_phase) * 0.65f +
                               sp1_triangle_osc(sn->rim_phase * 2U) * 0.35f) * sn->rim_env;

            /* Multi-burst clap re-trigger (~11 ms spacing) when morph near 0.5 */
            if (sn->clap_bursts > 0U) {
                sn->clap_timer++;
                if (sn->clap_timer >= 528U) {
                    sn->clap_timer = 0U;
                    sn->clap_bursts--;
                    sn->clap_env = 0.85f;
                }
            }

            const float raw_n = sp1_xorshift32_noise(&synth->rng_state);
            float n_lp = 0.0f, n_bp = 0.0f, n_hp = 0.0f;
            sp1_svf_process(&sn->noise_svf, raw_n, &n_lp, &n_bp, &n_hp);
            const float wire = (n_bp * 0.72f + n_hp * 0.28f) * sn->snap;

            /* Smooth 3-way morph: 0.0 Snare <-> 0.5 Clap Crunch <-> 1.0 Woody Rim */
            const float m = sn->morph;
            float w_snare = hh_v_clampf(1.0f - (m * 2.0f), 0.0f, 1.0f);
            float w_rim = hh_v_clampf((m - 0.5f) * 2.0f, 0.0f, 1.0f);
            float w_clap = 1.0f - w_snare - w_rim;

            const float s_sig = (body * 0.62f) + (wire * sn->noise_env * 0.75f);
            const float c_sig = (body * 0.25f) + (wire * sn->clap_env * 0.92f);
            const float r_sig = (rim * 0.95f) + (wire * sn->rim_env * 0.28f);

            snare_out = sp1_soft_clip((s_sig * w_snare + c_sig * w_clap + r_sig * w_rim) * 1.15f)
                        * sn->velocity * 0.78f;

            sn->body_env *= sn->body_decay;
            sn->noise_env *= sn->noise_decay;
            sn->clap_env *= sn->noise_decay;
            sn->rim_env *= sn->rim_decay;
            if (sn->clap_bursts == 0U &&
                sn->clap_env < SP1_DSP_ENV_FLOOR &&
                sn->noise_env < SP1_DSP_ENV_FLOOR &&
                sn->body_env < SP1_DSP_ENV_FLOOR &&
                sn->rim_env < SP1_DSP_ENV_FLOOR) {
                sn->active = false;
            }
        }

        /* ── Track 3: Swung Hat / Lo-Fi Shaker ──────────────────────────── */
        float hat_out = 0.0f;
        if (h->active) {
            float metal = 0.0f;
            for (uint32_t o = 0U; o < SP1_HH_HAT_OSCS; ++o) {
                h->osc_phase[o] += h->osc_inc[o];
                metal += (h->osc_phase[o] & 0x80000000U) ? 0.25f : -0.25f;
            }
            const float air = sp1_xorshift32_noise(&synth->rng_state);
            const float src = metal * (1.0f - h->morph * 0.85f) + air * (0.45f + h->morph * 0.65f);

            float h_lp = 0.0f, h_bp = 0.0f, h_hp = 0.0f;
            sp1_svf_process(&h->svf, src, &h_lp, &h_bp, &h_hp);

            if (h->attack_env < 1.0f) {
                h->attack_env += 0.0045f; /* ~4.6 ms soft shaker attack */
                if (h->attack_env > 1.0f) {
                    h->attack_env = 1.0f;
                }
            }
            const float filt = h_hp * (1.0f - h->morph * 0.55f) + h_bp * (0.25f + h->morph * 0.75f);
            hat_out = sp1_soft_clip(filt * 1.25f) * h->amp_env * h->attack_env * h->velocity * 0.52f;

            h->amp_env *= h->decay_coeff;
            if (h->amp_env < SP1_DSP_ENV_FLOOR) {
                h->amp_env = 0.0f;
                h->active = false;
            }
        }

        /* ── Track 4: Dusty Lo-Fi Chords + Optional Root Bass Layer ─────── */
        float chord_l = 0.0f;
        float chord_r = 0.0f;
        if (c->active) {
            /* Update stereo chord SVF every 16 samples (compute once, copy L -> R) */
            if ((i & 15U) == 0U) {
                const float mod_fc = hh_v_clampf(c->cutoff_hz + c->env_depth_hz * c->filt_env,
                                                 160.0f, 12000.0f);
                sp1_svf_set_params(&c->svf_l, mod_fc, c->q);
                hh_svf_copy_coeffs(&c->svf_r, &c->svf_l);
            }

            c->trem_phase += SP1_HH_TREM_INC;
            const float trem = sp1_sine_lut(c->trem_phase);
            const float trem_l = 1.0f + trem * (0.14f * c->stereo_spread);
            const float trem_r = 1.0f - trem * (0.14f * c->stereo_spread);

            float sum_l = 0.0f;
            float sum_r = 0.0f;
            bool any_note_alive = false;

            for (uint32_t n = 0U; n < SP1_HH_CHORD_NOTES; ++n) {
                const uint8_t note_bit = (uint8_t)(1U << n);
                if (c->strum_wait[n] > 0U) {
                    c->strum_wait[n]--;
                    if (c->strum_wait[n] == 0U) {
                        c->note_env[n] = 0.05f;
                        c->tine_env[n] = 1.0f;
                        c->note_attacking |= note_bit;
                    }
                    any_note_alive = true;
                    continue;
                }

                c->phase[n] += c->inc[n];
                float voice = 0.0f;
                if (c->engine == SP1_HH_ENGINE_RHODES) {
                    const float fund = sp1_sine_lut(c->phase[n]);
                    const float tine = sp1_sine_lut(c->phase[n] * 3U) * c->tine_env[n] * 0.34f;
                    const float h2 = sp1_sine_lut(c->phase[n] * 2U) * 0.14f;
                    voice = fund + h2 + tine;
                } else if (c->engine == SP1_HH_ENGINE_WURLI) {
                    const float fund = sp1_sine_lut(c->phase[n]);
                    const float reed = sp1_triangle_osc(c->phase[n] * 2U) * (0.28f + c->tine_env[n] * 0.45f);
                    voice = sp1_soft_clip((fund + reed + 0.08f) * 1.35f) - 0.08f;
                } else if (c->engine == SP1_HH_ENGINE_TAPE_BRASS) {
                    const float saw = ((float)(int32_t)c->phase[n] * SP1_DSP_INV_2147483648);
                    const float tri = sp1_triangle_osc(c->phase[n]);
                    voice = saw * 0.55f + tri * 0.45f;
                } else {
                    /* SP1_HH_ENGINE_LOFI_ORGAN */
                    const float d8 = sp1_sine_lut(c->phase[n]);
                    const float d4 = sp1_sine_lut(c->phase[n] * 2U) * 0.45f;
                    const float d2 = sp1_sine_lut(c->phase[n] * 3U) * 0.22f;
                    voice = sp1_soft_clip((d8 + d4 + d2) * 1.1f);
                }

                /* Explicit attack -> exponential decay phase transition */
                if ((c->note_attacking & note_bit) != 0U) {
                    c->note_env[n] += c->attack_rate;
                    if (c->note_env[n] >= 1.0f) {
                        c->note_env[n] = 1.0f;
                        c->note_attacking &= (uint8_t)(~note_bit);
                    }
                } else {
                    c->note_env[n] *= c->amp_decay;
                }
                c->tine_env[n] *= c->tine_decay;

                if (c->note_env[n] >= SP1_DSP_ENV_FLOOR) {
                    any_note_alive = true;
                } else {
                    c->note_env[n] = 0.0f;
                }

                const float sig = voice * c->note_env[n] * 0.28f;
                /* Subtle alternating stereo spread across chord tones */
                const float spread = c->stereo_spread * 0.35f;
                const float pan_l = (n & 1U) ? (1.0f - spread) : (1.0f + spread);
                const float pan_r = (n & 1U) ? (1.0f + spread) : (1.0f - spread);
                sum_l += sig * pan_l;
                sum_r += sig * pan_r;
            }

            /* Shared stereo Cytomic TPT SVF + warmth saturation */
            float lp_l = 0.0f, bp_l = 0.0f, hp_l = 0.0f;
            float lp_r = 0.0f, bp_r = 0.0f, hp_r = 0.0f;
            sp1_svf_process(&c->svf_l, sum_l, &lp_l, &bp_l, &hp_l);
            sp1_svf_process(&c->svf_r, sum_r, &lp_r, &bp_r, &hp_r);

            const float warm_drive = 1.0f + c->warmth * 0.85f;
            chord_l = sp1_soft_clip(lp_l * trem_l * warm_drive) * c->velocity;
            chord_r = sp1_soft_clip(lp_r * trem_r * warm_drive) * c->velocity;

            /* Optional -1 octave warm Root Bass Layer (centered mono glue) */
            if (c->root_bass_level > 0.01f && c->bass_env >= SP1_DSP_ENV_FLOOR) {
                c->bass_phase += c->bass_inc;
                const float b_sine = sp1_sine_lut(c->bass_phase);
                const float b_tri = sp1_triangle_osc(c->bass_phase);
                const float bass = sp1_soft_clip((b_sine * 0.78f + b_tri * 0.22f) * 1.15f)
                                   * c->bass_env * c->root_bass_level * c->velocity * 0.44f;
                chord_l += bass;
                chord_r += bass;
                any_note_alive = true;
            }

            c->bass_env *= c->bass_decay;
            c->filt_env *= c->filt_decay;
            if (!any_note_alive) {
                c->active = false;
            }
        }

        /* ── Per-Track Channel Strips, Kick Side-Chain Pump & Bus Routing ─ */
        const float duck = k->duck_env;
        float dl = 0.0f, dr = 0.0f;
        float sl = 0.0f, sr = 0.0f;
        float tl = 0.0f, tr = 0.0f;

        /* Track 0: Kick / 808 */
        {
            sp1_hh_strip_t *st = &synth->strip[SP1_HH_TRACK_KICK];
            const float x = hh_process_strip_tone(st, kick_out) * st->level;
            const float xl = x * st->pan_l;
            const float xr = x * st->pan_r;
            dl += xl;
            dr += xr;
            sl += xl * st->echo_send;
            sr += xr * st->echo_send;
        }
        /* Track 1: Snare / Rim (routed to Echo Throw bus too!) */
        {
            sp1_hh_strip_t *st = &synth->strip[SP1_HH_TRACK_SNARE];
            const float sc = 1.0f - duck * st->duck_depth * 0.55f;
            const float x = hh_process_strip_tone(st, snare_out) * st->level * sc;
            const float xl = x * st->pan_l;
            const float xr = x * st->pan_r;
            dl += xl;
            dr += xr;
            sl += xl * st->echo_send;
            sr += xr * st->echo_send;
            tl += xl;
            tr += xr;
        }
        /* Track 2: Hat / Shaker */
        {
            sp1_hh_strip_t *st = &synth->strip[SP1_HH_TRACK_HAT];
            const float sc = 1.0f - duck * st->duck_depth * 0.55f;
            const float x = hh_process_strip_tone(st, hat_out) * st->level * sc;
            const float xl = x * st->pan_l;
            const float xr = x * st->pan_r;
            dl += xl;
            dr += xr;
            sl += xl * st->echo_send;
            sr += xr * st->echo_send;
        }
        /* Track 3: Dusty Lo-Fi Chords (stereo symmetric tone filter, routed to Throw bus) */
        {
            sp1_hh_strip_t *st = &synth->strip[SP1_HH_TRACK_CHORD];
            const float sc = 1.0f - duck * st->duck_depth * 0.65f;
            const float xl = hh_process_strip_tone_ch(st, &st->tone_z, chord_l) * st->level * sc * st->pan_l * 1.4142f;
            const float xr = hh_process_strip_tone_ch(st, &st->tone_z_r, chord_r) * st->level * sc * st->pan_r * 1.4142f;
            dl += xl;
            dr += xr;
            sl += xl * st->echo_send;
            sr += xr * st->echo_send;
            tl += xl;
            tr += xr;
        }

        dry_l[i] = dl;
        dry_r[i] = dr;
        if (send_l != NULL) { send_l[i] = sl; }
        if (send_r != NULL) { send_r[i] = sr; }
        if (throw_l != NULL) { throw_l[i] = tl; }
        if (throw_r != NULL) { throw_r[i] = tr; }
    }
}
