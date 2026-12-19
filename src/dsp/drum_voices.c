#include "dsp/drum_voices.h"

#include <stddef.h>
#include <string.h>

/* ── Flash-Resident 257-Entry Sine Lookup Table (1028 B in .rodata, 0 B SRAM) ─ */

const float k_sine_lut_256[SP1_DSP_LUT_TABLE_LEN] = {
     0.00000000f,  0.02454123f,  0.04906767f,  0.07356456f,  0.09801714f,  0.12241068f,  0.14673047f,  0.17096189f,
     0.19509032f,  0.21910124f,  0.24298018f,  0.26671276f,  0.29028468f,  0.31368174f,  0.33688985f,  0.35989504f,
     0.38268343f,  0.40524131f,  0.42755509f,  0.44961133f,  0.47139674f,  0.49289819f,  0.51410274f,  0.53499762f,
     0.55557023f,  0.57580819f,  0.59569930f,  0.61523159f,  0.63439328f,  0.65317284f,  0.67155895f,  0.68954054f,
     0.70710678f,  0.72424708f,  0.74095113f,  0.75720885f,  0.77301045f,  0.78834643f,  0.80320753f,  0.81758481f,
     0.83146961f,  0.84485357f,  0.85772861f,  0.87008699f,  0.88192126f,  0.89322430f,  0.90398929f,  0.91420976f,
     0.92387953f,  0.93299280f,  0.94154407f,  0.94952818f,  0.95694034f,  0.96377607f,  0.97003125f,  0.97570213f,
     0.98078528f,  0.98527764f,  0.98917651f,  0.99247953f,  0.99518473f,  0.99729046f,  0.99879546f,  0.99969882f,
     1.00000000f,  0.99969882f,  0.99879546f,  0.99729046f,  0.99518473f,  0.99247953f,  0.98917651f,  0.98527764f,
     0.98078528f,  0.97570213f,  0.97003125f,  0.96377607f,  0.95694034f,  0.94952818f,  0.94154407f,  0.93299280f,
     0.92387953f,  0.91420976f,  0.90398929f,  0.89322430f,  0.88192126f,  0.87008699f,  0.85772861f,  0.84485357f,
     0.83146961f,  0.81758481f,  0.80320753f,  0.78834643f,  0.77301045f,  0.75720885f,  0.74095113f,  0.72424708f,
     0.70710678f,  0.68954054f,  0.67155895f,  0.65317284f,  0.63439328f,  0.61523159f,  0.59569930f,  0.57580819f,
     0.55557023f,  0.53499762f,  0.51410274f,  0.49289819f,  0.47139674f,  0.44961133f,  0.42755509f,  0.40524131f,
     0.38268343f,  0.35989504f,  0.33688985f,  0.31368174f,  0.29028468f,  0.26671276f,  0.24298018f,  0.21910124f,
     0.19509032f,  0.17096189f,  0.14673047f,  0.12241068f,  0.09801714f,  0.07356456f,  0.04906767f,  0.02454123f,
     0.00000000f, -0.02454123f, -0.04906767f, -0.07356456f, -0.09801714f, -0.12241068f, -0.14673047f, -0.17096189f,
    -0.19509032f, -0.21910124f, -0.24298018f, -0.26671276f, -0.29028468f, -0.31368174f, -0.33688985f, -0.35989504f,
    -0.38268343f, -0.40524131f, -0.42755509f, -0.44961133f, -0.47139674f, -0.49289819f, -0.51410274f, -0.53499762f,
    -0.55557023f, -0.57580819f, -0.59569930f, -0.61523159f, -0.63439328f, -0.65317284f, -0.67155895f, -0.68954054f,
    -0.70710678f, -0.72424708f, -0.74095113f, -0.75720885f, -0.77301045f, -0.78834643f, -0.80320753f, -0.81758481f,
    -0.83146961f, -0.84485357f, -0.85772861f, -0.87008699f, -0.88192126f, -0.89322430f, -0.90398929f, -0.91420976f,
    -0.92387953f, -0.93299280f, -0.94154407f, -0.94952818f, -0.95694034f, -0.96377607f, -0.97003125f, -0.97570213f,
    -0.98078528f, -0.98527764f, -0.98917651f, -0.99247953f, -0.99518473f, -0.99729046f, -0.99879546f, -0.99969882f,
    -1.00000000f, -0.99969882f, -0.99879546f, -0.99729046f, -0.99518473f, -0.99247953f, -0.98917651f, -0.98527764f,
    -0.98078528f, -0.97570213f, -0.97003125f, -0.96377607f, -0.95694034f, -0.94952818f, -0.94154407f, -0.93299280f,
    -0.92387953f, -0.91420976f, -0.90398929f, -0.89322430f, -0.88192126f, -0.87008699f, -0.85772861f, -0.84485357f,
    -0.83146961f, -0.81758481f, -0.80320753f, -0.78834643f, -0.77301045f, -0.75720885f, -0.74095113f, -0.72424708f,
    -0.70710678f, -0.68954054f, -0.67155895f, -0.65317284f, -0.63439328f, -0.61523159f, -0.59569930f, -0.57580819f,
    -0.55557023f, -0.53499762f, -0.51410274f, -0.49289819f, -0.47139674f, -0.44961133f, -0.42755509f, -0.40524131f,
    -0.38268343f, -0.35989504f, -0.33688985f, -0.31368174f, -0.29028468f, -0.26671276f, -0.24298018f, -0.21910124f,
    -0.19509032f, -0.17096189f, -0.14673047f, -0.12241068f, -0.09801714f, -0.07356456f, -0.04906767f, -0.02454123f,
     0.00000000f
};

/* ── Flash-Resident 257-Entry West-Coast Wavefolder LUT (1028 B in .rodata) ── */

const float k_wavefold_lut_256[SP1_DSP_LUT_TABLE_LEN] = {
     0.43935567f,  0.48341686f,  0.52287185f,  0.55742943f,  0.58683461f,  0.61087024f,  0.62935907f,  0.64216560f,
     0.64919794f,  0.65040880f,  0.64579695f,  0.63540798f,  0.61933464f,  0.59771717f,  0.57074285f,  0.53864521f,
     0.50170255f,  0.46023634f,  0.41460919f,  0.36522245f,  0.31251344f,  0.25695240f,  0.19903925f,  0.13929999f,
     0.07828290f,  0.01655436f, -0.04531438f, -0.10674264f, -0.16714543f, -0.22593877f, -0.28254503f, -0.33639827f,
    -0.38694978f, -0.43367326f, -0.47606987f, -0.51367313f, -0.54605359f, -0.57282364f, -0.59364212f, -0.60821825f,
    -0.61631531f, -0.61775386f, -0.61241436f, -0.60023922f, -0.58123446f, -0.55547059f, -0.52308297f, -0.48427165f,
    -0.43929994f, -0.38849288f, -0.33223474f, -0.27096623f, -0.20518118f, -0.13542300f, -0.06228047f,  0.01361547f,
     0.09159607f,  0.17096011f,  0.25097942f,  0.33090448f,  0.40997028f,  0.48740238f,  0.56242287f,  0.63425654f,
     0.70213687f,  0.76531261f,  0.82305384f,  0.87465876f,  0.91946030f,  0.95683235f,  0.98619574f,  1.00000000f,
     1.00000000f,  1.00000000f,  1.00000000f,  0.99639434f,  0.97817266f,  0.95197952f,  0.91801590f,  0.87654293f,
     0.82788002f,  0.77240247f,  0.71053839f,  0.64276534f,  0.56960684f,  0.49162835f,  0.40943310f,  0.32365763f,
     0.23496747f,  0.14405259f,  0.05162289f, -0.04160725f, -0.13491443f, -0.22757201f, -0.31885615f, -0.40805173f,
    -0.49445826f, -0.57739615f, -0.65621281f, -0.73028874f, -0.79904336f, -0.86194122f, -0.91849744f, -0.96828318f,
    -1.00000000f, -1.00000000f, -1.00000000f, -1.00000000f, -1.00000000f, -1.00000000f, -1.00000000f, -1.00000000f,
    -1.00000000f, -0.97180200f, -0.92777228f, -0.87687898f, -0.81948513f, -0.75599927f, -0.68687266f, -0.61259615f,
    -0.53369737f, -0.45073742f, -0.36430728f, -0.27502418f, -0.18352754f, -0.09047470f,  0.00346367f,  0.09760920f,
     0.00000000f, -0.09760920f, -0.00346367f,  0.09047470f,  0.18352754f,  0.27502418f,  0.36430728f,  0.45073742f,
     0.53369737f,  0.61259615f,  0.68687266f,  0.75599927f,  0.81948513f,  0.87687898f,  0.92777228f,  0.97180200f,
     1.00000000f,  1.00000000f,  1.00000000f,  1.00000000f,  1.00000000f,  1.00000000f,  1.00000000f,  1.00000000f,
     1.00000000f,  0.96828318f,  0.91849744f,  0.86194122f,  0.79904336f,  0.73028874f,  0.65621281f,  0.57739615f,
     0.49445826f,  0.40805173f,  0.31885615f,  0.22757201f,  0.13491443f,  0.04160725f, -0.05162289f, -0.14405259f,
    -0.23496747f, -0.32365763f, -0.40943310f, -0.49162835f, -0.56960684f, -0.64276534f, -0.71053839f, -0.77240247f,
    -0.82788002f, -0.87654293f, -0.91801590f, -0.95197952f, -0.97817266f, -0.99639434f, -1.00000000f, -1.00000000f,
    -1.00000000f, -1.00000000f, -0.98619574f, -0.95683235f, -0.91946030f, -0.87465876f, -0.82305384f, -0.76531261f,
    -0.70213687f, -0.63425654f, -0.56242287f, -0.48740238f, -0.40997028f, -0.33090448f, -0.25097942f, -0.17096011f,
    -0.09159607f, -0.01361547f,  0.06228047f,  0.13542300f,  0.20518118f,  0.27096623f,  0.33223474f,  0.38849288f,
     0.43929994f,  0.48427165f,  0.52308297f,  0.55547059f,  0.58123446f,  0.60023922f,  0.61241436f,  0.61775386f,
     0.61631531f,  0.60821825f,  0.59364212f,  0.57282364f,  0.54605359f,  0.51367313f,  0.47606987f,  0.43367326f,
     0.38694978f,  0.33639827f,  0.28254503f,  0.22593877f,  0.16714543f,  0.10674264f,  0.04531438f, -0.01655436f,
    -0.07828290f, -0.13929999f, -0.19903925f, -0.25695240f, -0.31251344f, -0.36522245f, -0.41460919f, -0.46023634f,
    -0.50170255f, -0.53864521f, -0.57074285f, -0.59771717f, -0.61933464f, -0.63540798f, -0.64579695f, -0.65040880f,
    -0.64919794f, -0.64216560f, -0.62935907f, -0.61087024f, -0.58683461f, -0.55742943f, -0.52287185f, -0.48341686f,
    -0.43935567f
};

/* 6 Inharmonic Metallic Square Ratios for Track 3 Hi-Hat (205..800 Hz base) */
static const float k_hat_metallic_hz[SP1_DSP_HAT_NUM_OSC] = {
    205.0f, 304.0f, 369.0f, 522.0f, 540.0f, 800.0f
};

/* Flash-resident MIDI note [24..87] (C1..D#6) to Hz LUT (256 B .rodata, 0 B SRAM). */
static const float k_midi_hz_lut_24_87[64] = {
    32.703196f,  34.647829f,  36.708096f,  38.890873f,  41.203445f,  43.653529f,  46.249303f,  48.999429f,
    51.913087f,  55.000000f,  58.270470f,  61.735413f,  65.406391f,  69.295658f,  73.416192f,  77.781746f,
    82.406889f,  87.307058f,  92.498606f,  97.998859f, 103.826174f, 110.000000f, 116.540940f, 123.470825f,
   130.812783f, 138.591315f, 146.832384f, 155.563492f, 164.813778f, 174.614116f, 184.997211f, 195.997718f,
   207.652349f, 220.000000f, 233.081881f, 246.941651f, 261.625565f, 277.182631f, 293.664768f, 311.126984f,
   329.627557f, 349.228231f, 369.994423f, 391.995436f, 415.304698f, 440.000000f, 466.163762f, 493.883301f,
   523.251131f, 554.365262f, 587.329536f, 622.253967f, 659.255114f, 698.456463f, 739.988845f, 783.990872f,
   830.609395f, 880.000000f, 932.327523f, 987.766603f, 1046.50226f, 1108.73052f, 1174.65907f, 1244.50793f
};

/* 4 Curated Drum + 303 Acid Bass Kit Presets in .rodata Flash (256 B, 0 B SRAM):
 *  - Kit 0: Classic 808 / 909 + Acid 303 (Boot Default)
 *  - Kit 1: Dry Woody Rim & Tight Sub Acid
 *  - Kit 2: Industrial FM & Squelchy 303
 *  - Kit 3: Lo-Fi Dub & Deep Square Bass */
static const float k_drum_kit_presets[SP1_DRUM_NUM_KITS][SP1_SEQ_NUM_TRACKS][SP1_DRUM_NUM_VOICE_PARAMS] = {
    {   /* Kit 0: Classic 808 / 909 + Acid */
        { 0.50f, 0.45f, 0.50f, 0.35f }, /* Kick: 45 Hz, balanced punch & drive */
        { 0.50f, 0.65f, 0.65f, 0.50f }, /* Snare: crisp rim-snare */
        { 0.50f, 0.20f, 0.50f, 0.50f }, /* Hat: tight closed metallic 808 hat */
        { 0.36f, 0.62f, 0.65f, 0.42f }, /* 303 Bass: classic acid saw squelch */
    },
    {   /* Kit 1: Dry Woody Rim & Tight Sub Acid */
        { 0.64f, 0.22f, 0.35f, 0.18f }, /* Kick: tight warm 54 Hz punch */
        { 0.52f, 0.08f, 0.15f, 0.35f }, /* Snare: pure woody 808 rimshot */
        { 0.66f, 0.08f, 0.65f, 0.30f }, /* Hat: ultra-short high metallic tick */
        { 0.28f, 0.35f, 0.45f, 0.32f }, /* 303 Bass: tight woody acid sub */
    },
    {   /* Kit 2: Industrial FM & Squelchy 303 */
        { 0.34f, 0.72f, 0.88f, 0.88f }, /* Kick: aggressive folded sub */
        { 0.72f, 0.82f, 0.75f, 0.84f }, /* Snare: bright metallic crack */
        { 0.22f, 0.55f, 0.32f, 0.15f }, /* Hat: dark clangorous gong cluster */
        { 0.48f, 0.86f, 0.85f, 0.55f }, /* 303 Bass: screaming high-res acid */
    },
    {   /* Kit 3: Lo-Fi Dub & Deep Square Bass */
        { 0.20f, 0.84f, 0.28f, 0.45f }, /* Kick: deep 35 Hz sound-system sub */
        { 0.38f, 0.55f, 0.80f, 0.26f }, /* Snare: dark vintage dub snare */
        { 0.56f, 0.72f, 0.68f, 0.78f }, /* Hat: shimmering open sizzle hat */
        { 0.24f, 0.42f, 0.38f, 0.68f }, /* 303 Bass: warm hollow square dub bass */
    },
};

/* Extended 303 kit presets: { wave_blend (0=Saw..1=Sq), accent_amt, drive } */
static const float k_bass_kit_extra[SP1_DRUM_NUM_KITS][3] = {
    { 0.00f, 0.65f, 0.35f }, /* Kit 0: Pure Saw, classic accent & warm drive */
    { 0.35f, 0.45f, 0.20f }, /* Kit 1: Saw/Sq blend, clean tight drive */
    { 0.15f, 0.90f, 0.75f }, /* Kit 2: Saw-heavy, aggressive accent & overdrive */
    { 0.90f, 0.40f, 0.28f }, /* Kit 3: Hollow Square dub bass */
};

#define SP1_DSP_BIPOLAR_LOW     0.45f
#define SP1_DSP_BIPOLAR_HIGH    0.55f
#define SP1_DSP_INV_BIPOLAR     2.22222222f /* 1.0f / 0.45f */

static inline float clamp01(float x) {
    if (x < 0.0f) {
        return 0.0f;
    }
    if (x > 1.0f) {
        return 1.0f;
    }
    return x;
}

/* Maps [0.0..1.0] with [0.45..0.55] center detent to [-1.0..+1.0]. */
static inline float bipolar_detent(float norm) {
    const float c = clamp01(norm);
    if (c >= SP1_DSP_BIPOLAR_LOW && c <= SP1_DSP_BIPOLAR_HIGH) {
        return 0.0f;
    }
    if (c < SP1_DSP_BIPOLAR_LOW) {
        return -((SP1_DSP_BIPOLAR_LOW - c) * SP1_DSP_INV_BIPOLAR);
    }
    return (c - SP1_DSP_BIPOLAR_HIGH) * SP1_DSP_INV_BIPOLAR;
}

/* ── Cytomic TPT SVF & 1-Pole Coefficient Updates (Control Rate Only) ────── */

static inline float fast_tan_pi_control(float w) {
    const float x = 3.14159265f * w;
    const float x2 = x * x;
    return x * (15.0f - x2) / (15.0f - (6.0f * x2));
}

static inline float fast_onepole_g_control(float cutoff_hz) {
    float w = cutoff_hz * SP1_DSP_INV_FS_HZ;
    if (w < 0.0005f) {
        w = 0.0005f;
    }
    if (w > 0.42f) {
        w = 0.42f;
    }
    const float g = fast_tan_pi_control(w);
    return g / (1.0f + g);
}

void sp1_svf_set_params(sp1_svf_t *f, float cutoff_hz, float q) {
    if (f == NULL) {
        return;
    }

    float w = cutoff_hz * SP1_DSP_INV_FS_HZ;
    if (w < 0.0004f) {
        w = 0.0004f; /* ~20 Hz floor */
    }
    if (w > 0.42f) {
        w = 0.42f;   /* 20.16 kHz ceiling (< Nyquist) */
    }

    if (q < 0.5f) {
        q = 0.5f;
    }
    if (q > 12.0f) {
        q = 12.0f;
    }

    const float g = fast_tan_pi_control(w);
    const float k = 1.0f / q;
    f->k = k;
    f->a1 = 1.0f / (1.0f + (g * (g + k)));
    f->a2 = g * f->a1;
    f->a3 = g * f->a2;
}

/* ── Control-Rate Parameter Helpers ──────────────────────────────────────── */

static void update_kick_coeffs(sp1_kick_voice_t *k) {
    const float tune_bi = bipolar_detent(k->tune_param);
    k->base_freq_hz = (tune_bi < 0.0f) ? (45.0f + (13.0f * tune_bi))   /* 32..45 Hz */
                                       : (45.0f + (30.0f * tune_bi));  /* 45..75 Hz */

    /* Morph amp decay from ~80 ms (0.99915f) to ~450 ms (0.99982f) */
    k->amp_decay_coeff = 0.99915f + (0.00067f * k->decay_param);
    k->pitch_decay_coeff = 0.99820f;
    k->click_decay_coeff = 0.99050f;
    k->pitch_span_base_hz = 65.0f + (180.0f * k->punch_param); /* 155 Hz at default 0.50 */
    k->pd_depth_scale = (1.2e8f + (6.0e8f * k->punch_param));  /* 4.2e8f at default 0.50 */
}

static void update_snare_coeffs(sp1_snare_voice_t *s) {
    const float pitch_bi = bipolar_detent(s->pitch_param);
    const float pitch_scale = (pitch_bi < 0.0f) ? (1.0f + (0.30f * pitch_bi))
                                                : (1.0f + (0.45f * pitch_bi));
    const float m = s->tone_morph;
    const float wd = s->wire_decay_param;
    const float wf = s->wire_filter_param;

    s->body_decay_coeff = 0.99885f + (0.00060f * m);
    s->noise_decay_coeff = 0.99820f + (0.00154f * wd);
    s->knock_decay_coeff = 0.99350f;
    s->body_freq_hz = 185.0f * pitch_scale;
    s->rim_freq_hz = (465.0f - (130.0f * m)) * pitch_scale;

    const float filter_offset = (wf - 0.50f) * 2400.0f;
    float svf_cutoff = 1900.0f + (950.0f * m) + filter_offset;
    if (svf_cutoff < 900.0f) {
        svf_cutoff = 900.0f;
    } else if (svf_cutoff > 5200.0f) {
        svf_cutoff = 5200.0f;
    }
    const float svf_q = 2.4f - (0.8f * m);
    sp1_svf_set_params(&s->wire_svf, svf_cutoff, svf_q);
}

static void update_hat_coeffs(sp1_hat_voice_t *h) {
    const float tune_bi = bipolar_detent(h->tune_param);
    const float tune_scale = (tune_bi < 0.0f) ? (1.0f + (0.35f * tune_bi))
                                               : (1.0f + (0.55f * tune_bi));
    for (uint32_t i = 0U; i < SP1_DSP_HAT_NUM_OSC; ++i) {
        h->phase_inc[i] = sp1_hz_to_phase_inc(k_hat_metallic_hz[i] * tune_scale);
    }

    const float m = h->decay_morph;
    h->amp_decay_coeff = 0.99895f + (0.00093f * m);

    const float cutoff = 2500.0f + (6200.0f * h->cutoff_param); /* 5,600 Hz at default 0.50 */
    sp1_svf_set_params(&h->hp_svf, cutoff, 2.25f);

    /* Default 0.50 -> metal_gain = 0.036f, noise_gain = 0.35f (matches original balance) */
    const float nm = h->noise_mix_param;
    h->metal_gain = 0.060f * (1.0f - (0.80f * nm));
    h->noise_gain = 0.70f * nm;
}

static inline float midi_note_to_hz(uint8_t midi_note) {
    if (midi_note <= 24U) {
        return k_midi_hz_lut_24_87[0];
    }
    if (midi_note >= 87U) {
        return k_midi_hz_lut_24_87[63];
    }
    return k_midi_hz_lut_24_87[midi_note - 24U];
}

/* Division-free PolyBLEP residual using precomputed inv_dt = 1.0f / dt. */
static inline float poly_blep(float t, float dt, float inv_dt) {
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

static void update_bass_coeffs(sp1_bass303_voice_t *b) {
    /* Filter decay: ~60 ms (0.99825f) .. ~700 ms (0.99985f) @ 48 kHz.
     * Accented notes snap faster (~0.45x decay time) for the classic 303 "wow" bark. */
    const float d = b->decay_param;
    const float inv_d = 1.0f - d;
    const float decay_step = 0.00014f + (inv_d * inv_d * 0.00160f);
    b->filter_decay_coeff = 1.0f - decay_step;
    b->accent_decay_coeff = 1.0f - (decay_step * 2.10f);
    if (b->accent_decay_coeff < 0.9945f) {
        b->accent_decay_coeff = 0.9945f;
    }
}

/* ── Division-Free Register-Resident Voice Segment Renderers ─────────────── */

#if defined(__GNUC__) || defined(__clang__)
#define SP1_DSP_NOINLINE __attribute__((noinline))
#else
#define SP1_DSP_NOINLINE
#endif

static SP1_DSP_NOINLINE void render_kick_segment(sp1_kick_voice_t *v,
                                                 sp1_track_strip_t *strip,
                                                 float *out_main_l,
                                                 float *out_main_r,
                                                 float *out_send_l,
                                                 float *out_send_r,
                                                 uint32_t start,
                                                 uint32_t end) {
    if (!v->active || start >= end) {
        return;
    }

    uint32_t phase = v->phase;
    float amp_env = v->amp_env;
    float pitch_env = v->pitch_env;
    float click_env = v->click_env;

    const float amp_decay = v->amp_decay_coeff;
    const float pitch_decay = v->pitch_decay_coeff;
    const float click_decay = v->click_decay_coeff;
    const uint32_t base_inc = sp1_hz_to_phase_inc(v->base_freq_hz);
    const float pitch_span_inc_f = v->pitch_span_hz * SP1_DSP_PHASE_SCALE;
    const float pd_depth_scale = v->pd_depth_scale;
    const float drive_param = v->drive_param;
    const float drive_gain = 1.15f + (drive_param * 1.15f);
    const float fold_mix = drive_param * 0.30f;
    const bool use_fold = (drive_param > 0.01f);

    const float ch_gain = v->velocity_gain * strip->level_gain;
    const float gain_l = ch_gain * strip->pan_l;
    const float gain_r = ch_gain * strip->pan_r;
    const float send_amt = strip->delay_send * ch_gain;
    const bool has_send = (send_amt > 0.001f) && (out_send_l != NULL) && (out_send_r != NULL);
    const uint8_t tone_mode = strip->tone_mode;
    const float tone_g = strip->tone_g;
    float tone_z = strip->tone_z;
    bool active = true;

    for (uint32_t i = start; i < end; ++i) {
        if (pitch_env > 0.0f) {
            phase += base_inc + (uint32_t)(pitch_span_inc_f * pitch_env);
            pitch_env *= pitch_decay;
            if (pitch_env < SP1_DSP_ENV_FLOOR) {
                pitch_env = 0.0f;
            }
        } else {
            phase += base_inc;
        }

        uint32_t pd_offset = 0U;
        float click_chirp = 0.0f;
        if (click_env > 0.0f) {
            pd_offset = (uint32_t)((int32_t)(click_env * pd_depth_scale));
            click_chirp = sp1_sine_lut((phase << 2U) + pd_offset) * click_env * 0.26f;
            click_env *= click_decay;
            if (click_env < SP1_DSP_ENV_FLOOR) {
                click_env = 0.0f;
            }
        }

        const float sub_sine = sp1_sine_lut(phase + pd_offset);
        const float sub_tri = sp1_triangle_osc(phase);
        const float core = (sub_sine * 0.85f) + (sub_tri * 0.15f) + click_chirp;
        const float pre_drive = core * drive_gain;

        const float sat = sp1_soft_clip(pre_drive);
        float shaped = sat;
        if (use_fold) {
            const float folded = sp1_wavefold_lut(pre_drive * 0.75f);
            shaped = sat + ((folded - sat) * fold_mix);
        }

        float sig = shaped * amp_env;
        if (tone_mode != 0U) {
            tone_z += tone_g * (sig - tone_z);
            sig = (tone_mode == 1U) ? tone_z : (sig - tone_z);
        }

        out_main_l[i] += sig * gain_l;
        out_main_r[i] += sig * gain_r;
        if (has_send) {
            const float snd = sig * send_amt;
            out_send_l[i] += snd;
            out_send_r[i] += snd;
        }

        amp_env *= amp_decay;
        if (amp_env < SP1_DSP_ENV_FLOOR) {
            amp_env = 0.0f;
            pitch_env = 0.0f;
            click_env = 0.0f;
            active = false;
            break;
        }
    }

#if !defined(__ARM_FP) || (__ARM_FP == 0)
    if (fabsf(tone_z) < SP1_DSP_DENORMAL_FLOOR) {
        tone_z = 0.0f;
    }
#endif
    strip->tone_z = tone_z;
    v->phase = phase;
    v->amp_env = amp_env;
    v->pitch_env = pitch_env;
    v->click_env = click_env;
    v->active = active;
}

static SP1_DSP_NOINLINE void render_snare_segment(sp1_snare_voice_t *v,
                                                  sp1_track_strip_t *strip,
                                                  float *out_main_l,
                                                  float *out_main_r,
                                                  float *out_send_l,
                                                  float *out_send_r,
                                                  uint32_t start,
                                                  uint32_t end) {
    if (!v->active || start >= end) {
        return;
    }

    uint32_t phase_body = v->phase_body;
    uint32_t phase_rim = v->phase_rim;
    uint32_t rng = v->rng;
    float ic1 = v->wire_svf.ic1eq;
    float ic2 = v->wire_svf.ic2eq;
    const float a1 = v->wire_svf.a1;
    const float a2 = v->wire_svf.a2;
    const float a3 = v->wire_svf.a3;
    const float svf_k = v->wire_svf.k;

    float body_env = v->body_env;
    float noise_env = v->noise_env;
    float knock_env = v->knock_env;

    const float body_decay = v->body_decay_coeff;
    const float noise_decay = v->noise_decay_coeff;
    const float knock_decay = v->knock_decay_coeff;
    const float m = v->tone_morph;
    const float body_weight = 0.45f + (0.30f * m);
    const float rim_weight = 0.85f - (0.50f * m);
    const float knock_m = (1.0f - m) * 0.85f;
    const float rim_leak = 0.12f * (1.0f - m);
    const float wire_gain = 0.05f + (0.75f * m);

    const float ch_gain = v->velocity_gain * strip->level_gain;
    const float gain_l = ch_gain * 0.96f * strip->pan_l;
    const float gain_r = ch_gain * 1.02f * strip->pan_r;
    const float send_amt = ch_gain * strip->delay_send;
    const bool has_send = (send_amt > 0.001f) && (out_send_l != NULL) && (out_send_r != NULL);
    const uint8_t tone_mode = strip->tone_mode;
    const float tone_g = strip->tone_g;
    float tone_z = strip->tone_z;

    const uint32_t body_base_inc = sp1_hz_to_phase_inc(v->body_freq_hz);
    const uint32_t rim_base_inc = sp1_hz_to_phase_inc(v->rim_freq_hz);
    const float body_knock_inc_f = 135.0f * SP1_DSP_PHASE_SCALE;
    const float rim_knock_inc_f = 245.0f * SP1_DSP_PHASE_SCALE;

    bool active = true;
    uint32_t i = start;

    while (i < end && body_env > 0.0f) {
        if (knock_env > 0.0f) {
            phase_body += body_base_inc + (uint32_t)(body_knock_inc_f * knock_env);
            phase_rim += rim_base_inc + (uint32_t)(rim_knock_inc_f * knock_env);
        } else {
            phase_body += body_base_inc;
            phase_rim += rim_base_inc;
        }

        const float osc_body =
            (0.65f * sp1_sine_lut(phase_body)) + (0.35f * sp1_triangle_osc(phase_body));
        const float osc_rim =
            (0.55f * sp1_triangle_osc(phase_rim)) + (0.45f * sp1_sine_lut(phase_rim));

        const float knock_boost = 1.0f + (knock_m * knock_env);
        const float resonator_raw =
            ((osc_body * body_weight) + (osc_rim * rim_weight)) * knock_boost;
        const float resonator = sp1_soft_clip(resonator_raw * 1.25f) * body_env;

        const float v0 = sp1_xorshift32_noise(&rng) + (osc_rim * rim_leak);
        const float v3 = v0 - ic2;
        const float v1 = (a1 * ic1) + (a2 * v3);
        const float v2 = ic2 + (a2 * ic1) + (a3 * v3);
        ic1 = (2.0f * v1) - ic1;
        ic2 = (2.0f * v2) - ic2;
        const float svf_hp = v0 - (svf_k * v1) - v2;

        const float wire_sig = ((v1 * 0.62f) + (svf_hp * 0.52f)) * noise_env * wire_gain;
        float sig = sp1_soft_clip(resonator + wire_sig);
        if (tone_mode != 0U) {
            tone_z += tone_g * (sig - tone_z);
            sig = (tone_mode == 1U) ? tone_z : (sig - tone_z);
        }

        out_main_l[i] += sig * gain_l;
        out_main_r[i] += sig * gain_r;
        if (has_send) {
            const float snd = sig * send_amt;
            out_send_l[i] += snd;
            out_send_r[i] += snd;
        }

        body_env *= body_decay;
        if (body_env < SP1_DSP_ENV_FLOOR) {
            body_env = 0.0f;
        }
        noise_env *= noise_decay;
        if (knock_env > 0.0f) {
            knock_env *= knock_decay;
            if (knock_env < SP1_DSP_ENV_FLOOR) {
                knock_env = 0.0f;
            }
        }

        ++i;
        if (body_env == 0.0f && noise_env < SP1_DSP_ENV_FLOOR) {
            noise_env = 0.0f;
            knock_env = 0.0f;
            active = false;
            break;
        }
    }

    if (active) {
        const float wire_scale = wire_gain;
        for (; i < end; ++i) {
            const float v0 = sp1_xorshift32_noise(&rng);
            const float v3 = v0 - ic2;
            const float v1 = (a1 * ic1) + (a2 * v3);
            const float v2 = ic2 + (a2 * ic1) + (a3 * v3);
            ic1 = (2.0f * v1) - ic1;
            ic2 = (2.0f * v2) - ic2;
            const float svf_hp = v0 - (svf_k * v1) - v2;

            const float wire_sig = ((v1 * 0.62f) + (svf_hp * 0.52f)) * noise_env * wire_scale;
            float sig = sp1_soft_clip(wire_sig);
            if (tone_mode != 0U) {
                tone_z += tone_g * (sig - tone_z);
                sig = (tone_mode == 1U) ? tone_z : (sig - tone_z);
            }

            out_main_l[i] += sig * gain_l;
            out_main_r[i] += sig * gain_r;
            if (has_send) {
                const float snd = sig * send_amt;
                out_send_l[i] += snd;
                out_send_r[i] += snd;
            }

            noise_env *= noise_decay;
            if (noise_env < SP1_DSP_ENV_FLOOR) {
                noise_env = 0.0f;
                knock_env = 0.0f;
                active = false;
                break;
            }
        }
    }

#if !defined(__ARM_FP) || (__ARM_FP == 0)
    if (fabsf(ic1) < SP1_DSP_DENORMAL_FLOOR) {
        ic1 = 0.0f;
    }
    if (fabsf(ic2) < SP1_DSP_DENORMAL_FLOOR) {
        ic2 = 0.0f;
    }
    if (fabsf(tone_z) < SP1_DSP_DENORMAL_FLOOR) {
        tone_z = 0.0f;
    }
#endif

    strip->tone_z = tone_z;
    v->phase_body = phase_body;
    v->phase_rim = phase_rim;
    v->rng = rng;
    v->wire_svf.ic1eq = ic1;
    v->wire_svf.ic2eq = ic2;
    v->body_env = body_env;
    v->noise_env = noise_env;
    v->knock_env = knock_env;
    v->active = active;
}

static SP1_DSP_NOINLINE void render_hat_segment(sp1_hat_voice_t *v,
                                                sp1_track_strip_t *strip,
                                                float *out_main_l,
                                                float *out_main_r,
                                                float *out_send_l,
                                                float *out_send_r,
                                                uint32_t start,
                                                uint32_t end) {
    if (!v->active || start >= end) {
        return;
    }

    uint32_t p0 = v->phase[0];
    uint32_t p1 = v->phase[3];
    uint32_t p2 = v->phase[5];
    const uint32_t inc0 = v->phase_inc[0];
    const uint32_t inc1 = v->phase_inc[3];
    const uint32_t inc2 = v->phase_inc[5];

    uint32_t rng = v->rng;
    float ic1 = v->hp_svf.ic1eq;
    float ic2 = v->hp_svf.ic2eq;
    const float a1 = v->hp_svf.a1;
    const float a2 = v->hp_svf.a2;
    const float a3 = v->hp_svf.a3;
    const float svf_k = v->hp_svf.k;

    float amp_env = v->amp_env;
    const float amp_decay = v->amp_decay_coeff;
    const float metal_gain = v->metal_gain;
    const float noise_gain = v->noise_gain;

    const float ch_gain = v->velocity_gain * strip->level_gain;
    const float gain_l = ch_gain * 0.76f * strip->pan_l;
    const float gain_r = ch_gain * 1.06f * strip->pan_r;
    const float send_amt = ch_gain * strip->delay_send;
    const bool has_send = (send_amt > 0.001f) && (out_send_l != NULL) && (out_send_r != NULL);
    const uint8_t tone_mode = strip->tone_mode;
    const float tone_g = strip->tone_g;
    float tone_z = strip->tone_z;
    bool active = true;

    for (uint32_t i = start; i < end; ++i) {
        p0 += inc0;
        p1 += inc1;
        p2 += inc2;

        int32_t metal_i = (((int32_t)(p0 >> 31U) * 2) - 1) * 4 +
                          (((int32_t)((p0 >> 28U) & 1U) * 2) - 1) * 6;
        metal_i += (((int32_t)(p1 >> 31U) * 2) - 1) * 4 +
                   (((int32_t)((p1 >> 28U) & 1U) * 2) - 1) * 6;
        metal_i += (((int32_t)(p2 >> 31U) * 2) - 1) * 4 +
                   (((int32_t)((p2 >> 28U) & 1U) * 2) - 1) * 6;

        const float v0 = ((float)metal_i * metal_gain) + (sp1_xorshift32_noise(&rng) * noise_gain);

        const float v3 = v0 - ic2;
        const float v1 = (a1 * ic1) + (a2 * v3);
        const float v2 = ic2 + (a2 * ic1) + (a3 * v3);
        ic1 = (2.0f * v1) - ic1;
        ic2 = (2.0f * v2) - ic2;
        const float hp_out = v0 - (svf_k * v1) - v2;

        float sig = sp1_soft_clip((hp_out * 0.82f) + (v1 * 0.32f)) * amp_env;
        if (tone_mode != 0U) {
            tone_z += tone_g * (sig - tone_z);
            sig = (tone_mode == 1U) ? tone_z : (sig - tone_z);
        }

        out_main_l[i] += sig * gain_l;
        out_main_r[i] += sig * gain_r;
        if (has_send) {
            const float snd = sig * send_amt;
            out_send_l[i] += snd;
            out_send_r[i] += snd;
        }

        amp_env *= amp_decay;
        if (amp_env < SP1_DSP_ENV_FLOOR) {
            amp_env = 0.0f;
            active = false;
            break;
        }
    }

#if !defined(__ARM_FP) || (__ARM_FP == 0)
    if (fabsf(ic1) < SP1_DSP_DENORMAL_FLOOR) {
        ic1 = 0.0f;
    }
    if (fabsf(ic2) < SP1_DSP_DENORMAL_FLOOR) {
        ic2 = 0.0f;
    }
    if (fabsf(tone_z) < SP1_DSP_DENORMAL_FLOOR) {
        tone_z = 0.0f;
    }
#endif

    strip->tone_z = tone_z;
    v->phase[0] = p0;
    v->phase[3] = p1;
    v->phase[5] = p2;
    v->rng = rng;
    v->hp_svf.ic1eq = ic1;
    v->hp_svf.ic2eq = ic2;
    v->amp_env = amp_env;
    v->active = active;
}

static SP1_DSP_NOINLINE void render_bass_segment(sp1_bass303_voice_t *v,
                                                 sp1_track_strip_t *strip,
                                                 float *out_main_l,
                                                 float *out_main_r,
                                                 float *out_send_l,
                                                 float *out_send_r,
                                                 uint32_t start,
                                                 uint32_t end) {
    if (!v->active || start >= end) {
        return;
    }

    uint32_t phase = v->phase;
    uint32_t gate_rem = v->gate_frames_rem;
    bool gate_open = v->gate_open;
    float cur_hz = v->current_freq_hz;
    const float tgt_hz = v->target_freq_hz;
    float lp1_z = v->lp1_z;
    float hp_z = v->hp_z;
    float amp_env = v->amp_env;
    float filter_env = v->filter_env;
    float accent_env = v->accent_env;
    float duck_env = v->kick_duck_env;

    const float filt_decay = v->accented ? v->accent_decay_coeff : v->filter_decay_coeff;
    const float wave_blend = v->wave_blend;
    const float pre_drive = 1.0f + (v->drive_param * 2.40f);
    const float base_cutoff_hz = 55.0f + (v->cutoff_param * v->cutoff_param * 6445.0f);
    const float env_mod_hz = v->env_mod_param * v->env_mod_param * 9500.0f;
    const float acc_mod_hz = v->accent_param * 5200.0f;
    const float base_q = 0.707f + (v->res_param * v->res_param * 9.80f);
    const float acc_q_boost = v->accent_param * 1.45f;

    /* ~60 ms exponential slide coefficient @ 48 kHz: 1 - exp(-1 / (0.060 * 48000)) ~= 0.000347 */
    const float slide_coeff = 0.00042f;
    /* ~1.5 ms anti-click attack (0.014f), ~15 ms smooth gate-off release (0.9968f) */
    const float amp_attack = 0.014f;
    const float amp_release = 0.9968f;
    /* ~35 Hz 1-pole sub-rumble HPF coefficient @ 48 kHz */
    const float hpf_g = 0.00456f;
    /* Automatic Kick side-chain ducking (~-5.0 dB peak dip, ~80 ms recovery) */
    const float duck_depth = 0.46f;
    const float duck_decay = 0.99974f;

    const float accent_decay = v->accent_decay_coeff;
    const float ch_gain = v->velocity_gain * strip->level_gain;
    const float gain_l = ch_gain * strip->pan_l;
    const float gain_r = ch_gain * strip->pan_r;
    const float send_l_gain = ch_gain * 0.95f * strip->delay_send;
    const float send_r_gain = ch_gain * 0.95f * strip->delay_send;
    const bool has_send = (strip->delay_send > 0.001f) && (out_send_l != NULL) && (out_send_r != NULL);
    const uint8_t tone_mode = strip->tone_mode;
    const float tone_g = strip->tone_g;
    float tone_z = strip->tone_z;
    bool active = true;

    /* Block-rate filter & PolyBLEP inv_dt update (1x per 80f / 1.67 ms block; zero inner-loop div). */
    float eff_cutoff = base_cutoff_hz + (env_mod_hz * filter_env) + (acc_mod_hz * accent_env);
    if (eff_cutoff < 45.0f) {
        eff_cutoff = 45.0f;
    } else if (eff_cutoff > 14000.0f) {
        eff_cutoff = 14000.0f;
    }
    float eff_q = base_q + (acc_q_boost * accent_env);
    if (eff_q > 11.5f) {
        eff_q = 11.5f;
    }

    const float lp1_g = fast_onepole_g_control(eff_cutoff * 1.15f);
    sp1_svf_set_params(&v->svf, eff_cutoff, eff_q);

    /* Hoist SVF state and coefficients into registers for the inner loop. */
    float ic1 = v->svf.ic1eq;
    float ic2 = v->svf.ic2eq;
    const float a1 = v->svf.a1;
    const float a2 = v->svf.a2;
    const float a3 = v->svf.a3;

    const float safe_hz = (cur_hz < 25.0f) ? 25.0f : cur_hz;
    const float dt = safe_hz * SP1_DSP_INV_FS_HZ;
    const float inv_dt = 1.0f / dt;
    uint32_t phase_inc = sp1_hz_to_phase_inc(cur_hz);
    const bool use_square = (wave_blend > 0.001f);

    for (uint32_t i = start; i < end; ++i) {
        /* Smooth exponential slide toward target frequency; only recompute phase_inc while sliding. */
        if (cur_hz != tgt_hz) {
            const float diff = tgt_hz - cur_hz;
            if (fabsf(diff) < 0.02f) {
                cur_hz = tgt_hz;
            } else {
                cur_hz += diff * slide_coeff;
            }
            phase_inc = sp1_hz_to_phase_inc(cur_hz);
        }

        phase += phase_inc;
        const float t = (float)(phase >> 8U) * (1.0f / 16777216.0f);

        /* PolyBLEP anti-aliased Sawtooth + Square with continuous blend */
        const float blep0 = poly_blep(t, dt, inv_dt);
        const float saw = (2.0f * t) - 1.0f - blep0;
        float osc = saw;
        if (use_square) {
            const float t_half = (t >= 0.5f) ? (t - 0.5f) : (t + 0.5f);
            const float sq = ((t < 0.5f) ? 1.0f : -1.0f) + blep0 - poly_blep(t_half, dt, inv_dt);
            osc = saw + (wave_blend * (sq - saw));
        }

        /* Pre-filter analog overdrive -> 3-pole 18 dB/oct Diode-style TPT filter */
        const float driven = sp1_soft_clip(osc * pre_drive);
        lp1_z += lp1_g * (driven - lp1_z);
        const float v0 = sp1_soft_clip(lp1_z * 1.12f);
        const float v3 = v0 - ic2;
        const float v1 = (a1 * ic1) + (a2 * v3);
        const float v2 = ic2 + (a2 * ic1) + (a3 * v3);
        ic1 = (2.0f * v1) - ic1;
        ic2 = (2.0f * v2) - ic2;

        /* Subtle ~35 Hz sub-rumble HPF to keep low-end clean under Kick */
        hp_z += hpf_g * (v2 - hp_z);
        float filt_sig = (v2 - hp_z) * 0.92f;
        if (filt_sig > 1.5f) {
            filt_sig = 1.5f;
        } else if (filt_sig < -1.5f) {
            filt_sig = -1.5f;
        }

        /* Anti-click VCA gate + accent boost + automatic Kick side-chain ducking */
        if (gate_open) {
            const float target_amp = 1.0f + (0.25f * accent_env);
            amp_env += amp_attack * (target_amp - amp_env);
            if (gate_rem > 0U) {
                gate_rem--;
                if (gate_rem == 0U) {
                    gate_open = false;
                }
            }
        } else {
            amp_env *= amp_release;
            if (amp_env < SP1_DSP_ENV_FLOOR) {
                amp_env = 0.0f;
                filter_env = 0.0f;
                accent_env = 0.0f;
                active = false;
                break;
            }
        }

        const float duck_gain = 1.0f - (duck_env * duck_depth);
        duck_env *= duck_decay;

        float sig = filt_sig * amp_env * duck_gain;
        if (tone_mode != 0U) {
            tone_z += tone_g * (sig - tone_z);
            sig = (tone_mode == 1U) ? tone_z : (sig - tone_z);
        }

        out_main_l[i] += sig * gain_l;
        out_main_r[i] += sig * gain_r;
        if (has_send) {
            out_send_l[i] += sig * send_l_gain;
            out_send_r[i] += sig * send_r_gain;
        }

        filter_env *= filt_decay;
        accent_env *= accent_decay;
    }

    if (duck_env < SP1_DSP_ENV_FLOOR) {
        duck_env = 0.0f;
    }
    if (filter_env < SP1_DSP_ENV_FLOOR) {
        filter_env = 0.0f;
    }
    if (accent_env < SP1_DSP_ENV_FLOOR) {
        accent_env = 0.0f;
    }

#if !defined(__ARM_FP) || (__ARM_FP == 0)
    if (fabsf(tone_z) < SP1_DSP_DENORMAL_FLOOR) {
        tone_z = 0.0f;
    }
    if (fabsf(lp1_z) < SP1_DSP_DENORMAL_FLOOR) {
        lp1_z = 0.0f;
    }
    if (fabsf(hp_z) < SP1_DSP_DENORMAL_FLOOR) {
        hp_z = 0.0f;
    }
    if (fabsf(ic1) < SP1_DSP_DENORMAL_FLOOR) {
        ic1 = 0.0f;
    }
    if (fabsf(ic2) < SP1_DSP_DENORMAL_FLOOR) {
        ic2 = 0.0f;
    }
#endif

    v->svf.ic1eq = ic1;
    v->svf.ic2eq = ic2;
    strip->tone_z = tone_z;
    v->phase = phase;
    v->gate_frames_rem = gate_rem;
    v->gate_open = gate_open;
    v->current_freq_hz = cur_hz;
    v->lp1_z = lp1_z;
    v->hp_z = hp_z;
    v->amp_env = amp_env;
    v->filter_env = filter_env;
    v->accent_env = accent_env;
    v->kick_duck_env = duck_env;
    v->active = active;
}

static SP1_DSP_NOINLINE void render_siren_block(sp1_dub_siren_t *s,
                                                float *out_main_l,
                                                float *out_main_r,
                                                float *out_send_l,
                                                float *out_send_r,
                                                uint32_t num_frames) {
    if (!s->gate && !s->active) {
        return;
    }

    uint32_t osc_phase = s->osc_phase;
    uint32_t lfo_phase = s->lfo_phase;
    const uint32_t lfo_inc = s->lfo_inc;
    const float base_hz = s->base_freq_hz;
    const float depth = s->lfo_depth;
    const uint8_t wave = s->wave;
    const float decay_coeff = s->decay_coeff;
    const float sweep_dir = s->sweep_dir;
    const float sweep_rate = s->sweep_rate;
    const bool sweep_to_tune = s->sweep_to_tune;
    const float send_gain = s->delay_send * 0.55f;
    const bool has_send = (send_gain > 0.001f) && (out_send_l != NULL) && (out_send_r != NULL);
    float env = s->amp_env;
    float duck_env = s->duck_env;
    float sweep_env = s->sweep_env;
    float lfo_vis = s->last_lfo_vis;
    bool active = true;

    /* Update 12 dB resonant Cytomic TPT LPF once per 2 ms block (zero inner-loop trig/div).
     * While gated ON, F3 sets live cutoff; on release, sweep_env sweeps cutoff Down or Up. */
    float eff_cutoff = s->base_cutoff_hz;
    if (!s->gate && sweep_dir != 0.0f) {
        if (sweep_dir < 0.0f) {
            eff_cutoff = s->base_cutoff_hz * (1.0f + (sweep_dir * 0.85f * sweep_env));
        } else {
            eff_cutoff = s->base_cutoff_hz + (sweep_dir * sweep_env * (9500.0f - s->base_cutoff_hz));
        }
    }
    if (eff_cutoff < 140.0f) {
        eff_cutoff = 140.0f;
    } else if (eff_cutoff > 9500.0f) {
        eff_cutoff = 9500.0f;
    }
    sp1_svf_set_params(&s->lpf, eff_cutoff, 2.2f);
    float ic1 = s->lpf.ic1eq;
    float ic2 = s->lpf.ic2eq;
    const float a1 = s->lpf.a1;
    const float a2 = s->lpf.a2;
    const float a3 = s->lpf.a3;
    uint32_t osc_inc = 0U; /* Set unconditionally on i == 0 below */

    for (uint32_t i = 0U; i < num_frames; ++i) {
        if (s->gate) {
            env += 0.0085f * (1.0f - env); /* ~2.5 ms smooth clickless attack */
            sweep_env *= 0.992f;           /* Reset release sweep cleanly while held */
        } else {
            env *= decay_coeff;            /* Adjustable DS71 VCA decay tail */
            sweep_env += sweep_rate * (1.0f - sweep_env);
            if (env < SP1_DSP_ENV_FLOOR) {
                env = 0.0f;
                sweep_env = 0.0f;
                active = false;
                break;
            }
        }

        /* Update LFO + pitch phase_inc every 8 samples (6 kHz control rate). */
        if ((i & 7U) == 0U) {
            lfo_phase += (lfo_inc << 3U);
            float mod_bi = 0.0f;
            switch (wave) {
            case SP1_SIREN_WAVE_TRIANGLE:
                mod_bi = sp1_triangle_osc(lfo_phase);
                lfo_vis = (mod_bi * 0.5f) + 0.5f;
                break;
            case SP1_SIREN_WAVE_SQUARE: {
                const bool high_tone = ((lfo_phase & 0x80000000U) == 0U);
                mod_bi = high_tone ? 1.0f : -0.65f;
                lfo_vis = high_tone ? 1.0f : 0.0f;
                break;
            }
            case SP1_SIREN_WAVE_SAW_DOWN: {
                const float saw_u = (float)(lfo_phase >> 16U) * (1.0f / 65536.0f);
                mod_bi = 1.0f - (2.0f * saw_u);
                lfo_vis = 1.0f - saw_u;
                break;
            }
            case SP1_SIREN_WAVE_SAW_UP: {
                const float saw_u = (float)(lfo_phase >> 16U) * (1.0f / 65536.0f);
                mod_bi = (2.0f * saw_u) - 1.0f;
                lfo_vis = saw_u;
                break;
            }
            default:
                lfo_vis = 0.5f;
                break;
            }

            float mod_mult = 1.0f + (mod_bi * depth);
            if (mod_mult < 0.35f) {
                mod_mult = 0.35f;
            }
            if (sweep_to_tune && !s->gate && sweep_dir != 0.0f) {
                float pitch_sweep = 1.0f + (sweep_dir * 0.65f * sweep_env);
                if (pitch_sweep < 0.30f) {
                    pitch_sweep = 0.30f;
                } else if (pitch_sweep > 2.20f) {
                    pitch_sweep = 2.20f;
                }
                mod_mult *= pitch_sweep;
            }
            osc_inc = sp1_hz_to_phase_inc(base_hz * mod_mult);
        }
        osc_phase += osc_inc;

        /* Analog-warm square-core VCO -> 12 dB resonant LPF -> VCA + subtle Kick duck */
        const float sine_core = sp1_sine_lut(osc_phase);
        const float sq_core = ((osc_phase & 0x80000000U) != 0U) ? -0.432f : 0.432f;
        const float v0 = sq_core + (sine_core * 0.45f);

        const float v3 = v0 - ic2;
        const float v1 = (a1 * ic1) + (a2 * v3);
        const float v2 = ic2 + (a2 * ic1) + (a3 * v3);
        ic1 = (2.0f * v1) - ic1;
        ic2 = (2.0f * v2) - ic2;

        const float duck_gain = 1.0f - (duck_env * 0.45f); /* Up to ~-5.2 dB subtle kick duck */
        duck_env *= 0.99977f;                              /* ~90 ms exponential recovery */

        const float sig = sp1_soft_clip(v2) * env * duck_gain * 0.14f;

        out_main_l[i] += sig;
        out_main_r[i] += sig;
        if (has_send) {
            const float snd = sig * send_gain;
            out_send_l[i] += snd;
            out_send_r[i] += snd;
        }
    }

    if (duck_env < SP1_DSP_ENV_FLOOR) {
        duck_env = 0.0f;
    }
#if !defined(__ARM_FP) || (__ARM_FP == 0)
    if (fabsf(ic1) < SP1_DSP_DENORMAL_FLOOR) {
        ic1 = 0.0f;
    }
    if (fabsf(ic2) < SP1_DSP_DENORMAL_FLOOR) {
        ic2 = 0.0f;
    }
#endif

    s->lpf.ic1eq = ic1;
    s->lpf.ic2eq = ic2;
    s->osc_phase = osc_phase;
    s->lfo_phase = lfo_phase;
    s->amp_env = env;
    s->duck_env = duck_env;
    s->sweep_env = sweep_env;
    s->last_lfo_vis = lfo_vis;
    s->active = s->gate || active;
}

/* ── Public API Implementation ───────────────────────────────────────────── */

void sp1_drum_voices_load_kit(sp1_drum_synth_t *synth, uint8_t kit_idx) {
    if (synth == NULL) {
        return;
    }
    const uint8_t k = (kit_idx < SP1_DRUM_NUM_KITS) ? kit_idx : 0U;

    synth->kick.tune_param  = k_drum_kit_presets[k][0][0];
    synth->kick.decay_param = k_drum_kit_presets[k][0][1];
    synth->kick.punch_param = k_drum_kit_presets[k][0][2];
    synth->kick.drive_param = k_drum_kit_presets[k][0][3];
    update_kick_coeffs(&synth->kick);

    synth->snare.pitch_param       = k_drum_kit_presets[k][1][0];
    synth->snare.tone_morph        = k_drum_kit_presets[k][1][1];
    synth->snare.wire_decay_param  = k_drum_kit_presets[k][1][2];
    synth->snare.wire_filter_param = k_drum_kit_presets[k][1][3];
    update_snare_coeffs(&synth->snare);

    synth->hat.tune_param      = k_drum_kit_presets[k][2][0];
    synth->hat.decay_morph     = k_drum_kit_presets[k][2][1];
    synth->hat.cutoff_param    = k_drum_kit_presets[k][2][2];
    synth->hat.noise_mix_param = k_drum_kit_presets[k][2][3];
    update_hat_coeffs(&synth->hat);

    synth->bass.cutoff_param  = k_drum_kit_presets[k][3][0];
    synth->bass.res_param     = k_drum_kit_presets[k][3][1];
    synth->bass.env_mod_param = k_drum_kit_presets[k][3][2];
    synth->bass.decay_param   = k_drum_kit_presets[k][3][3];
    synth->bass.wave_blend    = k_bass_kit_extra[k][0];
    synth->bass.accent_param  = k_bass_kit_extra[k][1];
    synth->bass.drive_param   = k_bass_kit_extra[k][2];
    update_bass_coeffs(&synth->bass);
}

void sp1_drum_voices_init(sp1_drum_synth_t *synth) {
    if (synth == NULL) {
        return;
    }
    memset(synth, 0, sizeof(*synth));

    synth->snare.rng = 0x2468ACE1U;
    sp1_svf_reset(&synth->snare.wire_svf);

    synth->hat.rng = 0xA5A55A5AU;
    sp1_svf_reset(&synth->hat.hp_svf);

    sp1_svf_reset(&synth->bass.svf);
    synth->bass.current_freq_hz = 55.0f;
    synth->bass.target_freq_hz = 55.0f;

    sp1_drum_voices_load_kit(synth, 0U);
    synth->kick.pitch_span_hz = synth->kick.pitch_span_base_hz;

    /* Default Channel Strip: unity level (1.0), centered pan, flat tone bypass,
     * and selective Dub Delay sends on Snare (0.55) + subtle 303 Bass (0.25), keeping Kick & Hat dry. */
    static const float k_default_sends[SP1_SEQ_NUM_TRACKS] = { 0.0f, 0.55f, 0.0f, 0.25f };
    for (uint8_t t = 0U; t < SP1_SEQ_NUM_TRACKS; ++t) {
        synth->strips[t].level_gain = 1.0f;
        synth->strips[t].pan_l = 1.0f;
        synth->strips[t].pan_r = 1.0f;
        synth->strips[t].delay_send = k_default_sends[t];
        synth->strips[t].tone_g = 0.5f;
        synth->strips[t].tone_z = 0.0f;
        synth->strips[t].tone_mode = 0U; /* Bypassed inside [0.45..0.55] */
    }

    sp1_svf_reset(&synth->siren.lpf);
    const sp1_siren_config_t default_siren = {
        .gate = false,
        .wave = SP1_SIREN_WAVE_TRIANGLE,
        .retrig_seq = 0U,
        .sweep_to_tune = true,
        .lfo_sync = false,
        .pad = { 0U, 0U, 0U },
        .tune = 0.42f,
        .lfo_rate = 0.35f,
        .sweep = 0.32f,
        .decay_throw = 0.55f,
        .bpm_x100 = 12000U
    };
    sp1_drum_voices_set_siren_ex(synth, &default_siren);
}

void sp1_drum_voices_set_kick_params(sp1_drum_synth_t *synth,
                                     float decay_0_to_1,
                                     float drive_0_to_1) {
    if (synth == NULL) {
        return;
    }
    synth->kick.decay_param = clamp01(decay_0_to_1);
    synth->kick.drive_param = clamp01(drive_0_to_1);
    update_kick_coeffs(&synth->kick);
}

void sp1_drum_voices_set_snare_morph(sp1_drum_synth_t *synth,
                                     float morph_0_rim_to_1_snare) {
    if (synth == NULL) {
        return;
    }
    const float c = clamp01(morph_0_rim_to_1_snare);
    synth->snare.tone_morph = c;
    synth->snare.wire_decay_param = c;
    update_snare_coeffs(&synth->snare);
}

void sp1_drum_voices_set_hat_decay(sp1_drum_synth_t *synth,
                                   float decay_0_closed_to_1_open) {
    if (synth == NULL) {
        return;
    }
    synth->hat.decay_morph = clamp01(decay_0_closed_to_1_open);
    update_hat_coeffs(&synth->hat);
}

void sp1_drum_voices_set_bass_cutoff(sp1_drum_synth_t *synth,
                                     float cutoff_0_to_1) {
    if (synth == NULL) {
        return;
    }
    synth->bass.cutoff_param = clamp01(cutoff_0_to_1);
}

void sp1_drum_voices_set_perc_timbre(sp1_drum_synth_t *synth,
                                     float timbre_0_to_1) {
    sp1_drum_voices_set_bass_cutoff(synth, timbre_0_to_1);
}

void sp1_drum_voices_set_bass_extra(sp1_drum_synth_t *synth,
                                    float wave_blend_0_to_1,
                                    float accent_amt_0_to_1,
                                    float drive_0_to_1) {
    if (synth == NULL) {
        return;
    }
    synth->bass.wave_blend = clamp01(wave_blend_0_to_1);
    synth->bass.accent_param = clamp01(accent_amt_0_to_1);
    synth->bass.drive_param = clamp01(drive_0_to_1);
}

void sp1_drum_voices_release_bass(sp1_drum_synth_t *synth) {
    if (synth == NULL) {
        return;
    }
    synth->bass.gate_open = false;
    synth->bass.gate_frames_rem = 0U;
}

void sp1_drum_voices_set_voice_param(sp1_drum_synth_t *synth,
                                     uint8_t track,
                                     uint8_t param_idx,
                                     float norm_0_to_1) {
    if (synth == NULL || track >= SP1_SEQ_NUM_TRACKS || param_idx >= SP1_DRUM_NUM_VOICE_PARAMS) {
        return;
    }
    const float c = clamp01(norm_0_to_1);
    if (sp1_drum_voices_get_voice_param(synth, track, param_idx) == c) {
        return;
    }

    switch (track) {
    case 0U:
        if (param_idx == 0U) { synth->kick.tune_param = c; }
        else if (param_idx == 1U) { synth->kick.decay_param = c; }
        else if (param_idx == 2U) { synth->kick.punch_param = c; }
        else { synth->kick.drive_param = c; }
        update_kick_coeffs(&synth->kick);
        break;
    case 1U:
        if (param_idx == 0U) { synth->snare.pitch_param = c; }
        else if (param_idx == 1U) { synth->snare.tone_morph = c; }
        else if (param_idx == 2U) { synth->snare.wire_decay_param = c; }
        else { synth->snare.wire_filter_param = c; }
        update_snare_coeffs(&synth->snare);
        break;
    case 2U:
        if (param_idx == 0U) { synth->hat.tune_param = c; }
        else if (param_idx == 1U) { synth->hat.decay_morph = c; }
        else if (param_idx == 2U) { synth->hat.cutoff_param = c; }
        else { synth->hat.noise_mix_param = c; }
        update_hat_coeffs(&synth->hat);
        break;
    case 3U:
        if (param_idx == 0U) { synth->bass.cutoff_param = c; }
        else if (param_idx == 1U) { synth->bass.res_param = c; }
        else if (param_idx == 2U) { synth->bass.env_mod_param = c; }
        else { synth->bass.decay_param = c; }
        update_bass_coeffs(&synth->bass);
        break;
    default:
        break;
    }
}

float sp1_drum_voices_get_voice_param(const sp1_drum_synth_t *synth,
                                      uint8_t track,
                                      uint8_t param_idx) {
    if (synth == NULL || track >= SP1_SEQ_NUM_TRACKS || param_idx >= SP1_DRUM_NUM_VOICE_PARAMS) {
        return 0.5f;
    }
    switch (track) {
    case 0U:
        if (param_idx == 0U) { return synth->kick.tune_param; }
        if (param_idx == 1U) { return synth->kick.decay_param; }
        if (param_idx == 2U) { return synth->kick.punch_param; }
        return synth->kick.drive_param;
    case 1U:
        if (param_idx == 0U) { return synth->snare.pitch_param; }
        if (param_idx == 1U) { return synth->snare.tone_morph; }
        if (param_idx == 2U) { return synth->snare.wire_decay_param; }
        return synth->snare.wire_filter_param;
    case 2U:
        if (param_idx == 0U) { return synth->hat.tune_param; }
        if (param_idx == 1U) { return synth->hat.decay_morph; }
        if (param_idx == 2U) { return synth->hat.cutoff_param; }
        return synth->hat.noise_mix_param;
    case 3U:
        if (param_idx == 0U) { return synth->bass.cutoff_param; }
        if (param_idx == 1U) { return synth->bass.res_param; }
        if (param_idx == 2U) { return synth->bass.env_mod_param; }
        return synth->bass.decay_param;
    default:
        return 0.5f;
    }
}

void sp1_drum_voices_set_track_mix(sp1_drum_synth_t *synth,
                                   uint8_t track,
                                   float level_0_to_1,
                                   float pan_0_to_1,
                                   float delay_send_0_to_1,
                                   float tone_0_to_1) {
    if (synth == NULL || track >= SP1_SEQ_NUM_TRACKS) {
        return;
    }
    sp1_track_strip_t *st = &synth->strips[track];

    /* 0.87f default maps to ~1.00f unity gain, with +1.2 dB headroom at 1.0f */
    st->level_gain = clamp01(level_0_to_1) * 1.15f;

    const float pan_bi = bipolar_detent(pan_0_to_1);
    if (pan_bi == 0.0f) {
        st->pan_l = 1.0f;
        st->pan_r = 1.0f;
    } else if (pan_bi < 0.0f) {
        st->pan_l = 1.0f + (-0.30f * pan_bi); /* up to 1.30f hard left */
        st->pan_r = 1.0f + pan_bi;            /* down to 0.0f */
    } else {
        st->pan_l = 1.0f - pan_bi;            /* down to 0.0f */
        st->pan_r = 1.0f + (0.30f * pan_bi);  /* up to 1.30f hard right */
    }

    st->delay_send = clamp01(delay_send_0_to_1);

    /* Per-track Tone Filter: strictly bypassed (tone_mode = 0) inside [0.45..0.55] */
    const float tone_bi = bipolar_detent(tone_0_to_1);
    if (tone_bi == 0.0f) {
        st->tone_mode = 0U;
    } else if (tone_bi < 0.0f) {
        const float mag = -tone_bi;
        const float inv = 1.0f - mag;
        const float cutoff = 180.0f + (inv * inv * 14000.0f);
        st->tone_g = fast_onepole_g_control(cutoff);
        st->tone_mode = 1U;
    } else {
        const float cutoff = 30.0f + (tone_bi * tone_bi * 4500.0f);
        st->tone_g = fast_onepole_g_control(cutoff);
        st->tone_mode = 2U;
    }
}

void sp1_drum_voices_set_siren_ex(sp1_drum_synth_t *synth,
                                  const sp1_siren_config_t *cfg) {
    if (synth == NULL || cfg == NULL) {
        return;
    }

    static const float k_wave_depth[SP1_SIREN_WAVE_COUNT] = {
        0.55f, /* T1: Smooth Triangle Wail */
        0.48f, /* T2: 2-Tone Square Alarm */
        0.62f, /* T3: Falling Saw (Laser Drop) */
        0.62f  /* T4: Rising Saw (Alarm Climb) */
    };
    static const float k_sync_mults[7] = {
        0.5f,       /* 1/2 note */
        1.0f,       /* 1/4 note */
        1.3333333f, /* dotted 1/8 */
        2.0f,       /* 1/8 note */
        4.0f,       /* 1/16 note */
        6.0f,       /* 1/16T triplet */
        8.0f        /* 1/32 note */
    };

    sp1_dub_siren_t *sr = &synth->siren;
    const bool retrig = (cfg->retrig_seq != sr->last_retrig_seq);
    const bool rising_gate = cfg->gate && !sr->gate;
    if (retrig || (rising_gate && !sr->active)) {
        sr->lfo_phase = 0U;
        sr->sweep_env = 0.0f;
        sr->last_retrig_seq = cfg->retrig_seq;
    } else if (rising_gate) {
        sr->sweep_env = 0.0f;
    }

    sr->gate = cfg->gate;
    if (cfg->gate) {
        sr->active = true;
    }

    const uint8_t wave = (cfg->wave < SP1_SIREN_WAVE_COUNT) ? cfg->wave : 0U;
    sr->wave = wave;
    sr->lfo_depth = k_wave_depth[wave];
    sr->sweep_to_tune = cfg->sweep_to_tune;

    const float p = clamp01(cfg->tune);
    sr->base_freq_hz = 65.0f + (p * p * 3135.0f); /* 65 Hz .. 3,200 Hz */

    const float r = clamp01(cfg->lfo_rate);
    float rate_hz = 0.40f + (r * r * 17.60f); /* Free: 0.4 Hz .. 18.0 Hz */
    if (cfg->lfo_sync) {
        const uint32_t bpm_clamped =
            (cfg->bpm_x100 >= 4000U && cfg->bpm_x100 <= 30000U) ? cfg->bpm_x100 : 12000U;
        const float beat_hz = (float)bpm_clamped * (0.01f / 60.0f);
        uint32_t div_idx = (uint32_t)(r * 6.999f);
        if (div_idx > 6U) {
            div_idx = 6U;
        }
        rate_hz = beat_hz * k_sync_mults[div_idx];
    }
    sr->lfo_inc = sp1_hz_to_phase_inc(rate_hz);

    const float sw = clamp01(cfg->sweep);
    sr->base_cutoff_hz = 380.0f + (sw * sw * 6800.0f); /* 380 Hz .. 7,180 Hz live cutoff */
    if (sw >= 0.42f && sw <= 0.58f) {
        sr->sweep_dir = 0.0f;
    } else if (sw < 0.42f) {
        sr->sweep_dir = -((0.42f - sw) * (1.0f / 0.42f));
    } else {
        sr->sweep_dir = (sw - 0.58f) * (1.0f / 0.42f);
    }

    const float dt = clamp01(cfg->decay_throw);
    const float one_minus_dt = 1.0f - dt;
    const float decay_step = 0.000065f + (one_minus_dt * one_minus_dt * 0.002435f);
    sr->decay_coeff = 1.0f - decay_step;
    sr->sweep_rate = decay_step * 2.2f;
    sr->delay_send = dt;
}

void sp1_drum_voices_set_siren(sp1_drum_synth_t *synth,
                               bool gate,
                               float pitch_0_to_1,
                               float lfo_rate_0_to_1,
                               float lfo_shape_0_to_1,
                               float delay_send_0_to_1) {
    if (synth == NULL) {
        return;
    }
    const float sh = clamp01(lfo_shape_0_to_1);
    uint8_t wave = SP1_SIREN_WAVE_TRIANGLE;
    if (sh > 0.58f) {
        wave = SP1_SIREN_WAVE_SQUARE;
    }
    const sp1_siren_config_t cfg = {
        .gate = gate,
        .wave = wave,
        .retrig_seq = synth->siren.last_retrig_seq,
        .sweep_to_tune = false,
        .lfo_sync = false,
        .pad = { 0U, 0U, 0U },
        .tune = pitch_0_to_1,
        .lfo_rate = lfo_rate_0_to_1,
        .sweep = 0.50f,
        .decay_throw = delay_send_0_to_1,
        .bpm_x100 = 12000U
    };
    sp1_drum_voices_set_siren_ex(synth, &cfg);
}

float sp1_drum_voices_get_siren_lfo_level(const sp1_drum_synth_t *synth) {
    return (synth != NULL) ? synth->siren.last_lfo_vis : 0.5f;
}

bool sp1_drum_voices_is_siren_active(const sp1_drum_synth_t *synth) {
    return (synth != NULL) ? (synth->siren.gate || synth->siren.active) : false;
}

void sp1_drum_voices_trigger_bass(sp1_drum_synth_t *synth,
                                  uint8_t midi_note,
                                  uint8_t velocity,
                                  bool accent,
                                  bool slide,
                                  uint32_t gate_frames) {
    if (synth == NULL || velocity == 0U) {
        return;
    }

    sp1_bass303_voice_t *b = &synth->bass;
    const float vel_norm = (float)(velocity & 0x7FU) * SP1_DSP_INV_127;
    const float next_hz = midi_note_to_hz(midi_note);
    const bool legato_slide = slide && b->active && b->amp_env > 0.05f;

    b->target_freq_hz = next_hz;
    if (!legato_slide) {
        /* Non-slide: snap pitch immediately and retrigger filter/accent envelopes
         * without hard-resetting oscillator phase or filter state (click-free!). */
        b->current_freq_hz = next_hz;
        b->filter_env = 1.0f;
        b->accent_env = accent ? (0.35f + (0.65f * b->accent_param)) : 0.0f;
        b->accented = accent;
    } else {
        /* Slide: glide smoothly from current_freq_hz -> target_freq_hz, keep gate open;
         * gently refresh accent if the slid-to step is accented. */
        if (accent) {
            const float target_acc = 0.35f + (0.65f * b->accent_param);
            if (target_acc > b->accent_env) {
                b->accent_env = target_acc;
            }
            b->accented = true;
        }
    }

    b->velocity_gain = vel_norm * (accent ? 0.56f : 0.46f);
    b->gate_frames_rem = (gate_frames >= 96U) ? gate_frames : 3600U;
    b->gate_open = true;
    b->active = true;
}

void sp1_drum_voices_trigger(sp1_drum_synth_t *synth,
                             uint8_t track,
                             uint8_t velocity,
                             bool accent) {
    if (synth == NULL || velocity == 0U) {
        return;
    }

    const float vel_norm = (float)(velocity & 0x7FU) * SP1_DSP_INV_127;
    const float accent_boost = accent ? 1.15f : 1.0f;
    const float gain = vel_norm * accent_boost;

    switch (track) {
    case 0U: { /* Track 1: Kick / Sub */
        sp1_kick_voice_t *k = &synth->kick;
        k->phase = 0U;
        k->amp_env = 1.0f;
        k->pitch_env = 1.0f;
        k->click_env = 1.0f;
        k->pitch_span_hz = k->pitch_span_base_hz + (accent ? 20.0f : 0.0f);
        k->velocity_gain = gain * 0.72f;
        k->active = true;

        /* Automatic Kick side-chain ducking on Dub Siren (~-5 dB, ~90 ms) and
         * Track 4 303 Bass (~-5 dB, ~80 ms) so Kick punches cleanly through sub-bass. */
        const float duck_target = clamp01(vel_norm * (accent ? 1.0f : 0.85f));
        if (duck_target > synth->siren.duck_env) {
            synth->siren.duck_env = duck_target;
        }
        if (duck_target > synth->bass.kick_duck_env) {
            synth->bass.kick_duck_env = duck_target;
        }
        break;
    }
    case 1U: { /* Track 2: Snare / Rimshot */
        sp1_snare_voice_t *s = &synth->snare;
        s->phase_body = 0U;
        s->phase_rim = 0x20000000U;
        s->body_env = 1.0f;
        s->noise_env = 1.0f;
        s->knock_env = 1.0f;
        s->velocity_gain = gain * 0.58f;
        s->active = true;
        break;
    }
    case 2U: { /* Track 3: 6-Oscillator Inharmonic Metallic Hi-Hat */
        sp1_hat_voice_t *h = &synth->hat;
        h->amp_env = 1.0f;
        h->velocity_gain = gain * 0.42f;
        h->active = true;
        break;
    }
    case 3U: { /* Track 4: 303 Acid Bass (default A1 = 33 when triggered directly) */
        sp1_drum_voices_trigger_bass(synth, 33U, velocity, accent, false, 4800U);
        break;
    }
    default:
        break;
    }
}

void sp1_drum_voices_render_block(sp1_drum_synth_t *synth,
                                  const sp1_seq_trigger_event_t *triggers,
                                  uint32_t num_triggers,
                                  float *out_main_l,
                                  float *out_main_r,
                                  float *out_send_l,
                                  float *out_send_r,
                                  uint32_t num_frames) {
    if (synth == NULL || out_main_l == NULL || out_main_r == NULL || num_frames == 0U) {
        return;
    }

    const size_t bytes = (size_t)num_frames * sizeof(float);
    memset(out_main_l, 0, bytes);
    memset(out_main_r, 0, bytes);
    if (out_send_l != NULL) {
        memset(out_send_l, 0, bytes);
    }
    if (out_send_r != NULL) {
        memset(out_send_r, 0, bytes);
    }

    const bool any_drum = (num_triggers > 0U) ||
                          synth->kick.active || synth->snare.active ||
                          synth->hat.active || synth->bass.active;
    const bool any_siren = synth->siren.gate || synth->siren.active;
    if (!any_drum && !any_siren) {
        return;
    }

    if (any_drum) {
        uint32_t next_trig = 0U;
        uint32_t cursor = 0U;

        while (cursor < num_frames) {
            while (triggers != NULL && next_trig < num_triggers &&
                   triggers[next_trig].block_offset <= cursor) {
                const sp1_seq_trigger_event_t *ev = &triggers[next_trig];
                if (ev->track == SP1_SEQ_TRACK_BASS) {
                    const uint8_t note = (ev->midi_note >= SP1_BASS_NOTE_MIN) ? ev->midi_note : 33U;
                    const uint32_t gate = (ev->gate_frames >= 96U) ? ev->gate_frames : 4800U;
                    sp1_drum_voices_trigger_bass(
                        synth, note, ev->velocity, ev->accent, ev->slide, gate);
                } else {
                    sp1_drum_voices_trigger(synth, ev->track, ev->velocity, ev->accent);
                }
                next_trig++;
            }

            uint32_t seg_end = num_frames;
            if (triggers != NULL && next_trig < num_triggers) {
                const uint32_t next_off = (uint32_t)triggers[next_trig].block_offset;
                if (next_off < seg_end) {
                    seg_end = next_off;
                }
            }

            if (seg_end > cursor) {
                if (synth->kick.active) {
                    render_kick_segment(&synth->kick, &synth->strips[0],
                                        out_main_l, out_main_r, out_send_l, out_send_r,
                                        cursor, seg_end);
                }
                if (synth->snare.active) {
                    render_snare_segment(&synth->snare, &synth->strips[1],
                                         out_main_l, out_main_r, out_send_l, out_send_r,
                                         cursor, seg_end);
                }
                if (synth->hat.active) {
                    render_hat_segment(&synth->hat, &synth->strips[2],
                                       out_main_l, out_main_r, out_send_l, out_send_r,
                                       cursor, seg_end);
                }
                if (synth->bass.active) {
                    render_bass_segment(&synth->bass, &synth->strips[3],
                                        out_main_l, out_main_r, out_send_l, out_send_r,
                                        cursor, seg_end);
                }
                cursor = seg_end;
            }
        }
    }

    if (any_siren) {
        render_siren_block(&synth->siren, out_main_l, out_main_r, out_send_l, out_send_r, num_frames);
    }
}
