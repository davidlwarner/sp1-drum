#include "core/hiphop_seq.h"
#include "dsp/hiphop_fx.h"
#include "dsp/hiphop_voices.h"
#include "hal/sp1_hal.h"
#include "hal/sp1_hal_host.h"

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char *prog) {
    printf("Usage: %s [options]\n"
           "  --wav <path>          Output 48 kHz 16-bit stereo WAV path\n"
           "  --midi-csv <path>     Optional MIDI event log CSV path\n"
           "  --kit <0..3>          Hip-Hop kit (0=90s Boom-Bap, 1=Dilla Donuts, 2=Midnight Lo-Fi, 3=Dusty 808 Soul)\n"
           "  --prog <0..5>         4-bar jazz progression override (0..5)\n"
           "  --bpm <60..140>       Tempo override in BPM\n"
           "  --swing <0.50..0.70>  Global MPC swing override\n"
           "  --duration-ms <ms>    Render duration in milliseconds (default 10000)\n"
           "  --demo-mfx            Demonstrate Vinyl Brake, DJFX Looper, and Drum Drop mid-render\n"
           "  --quiet               Suppress summary stdout\n",
           prog);
}

int main(int argc, char **argv) {
    const char *wav_path = "sp1_hiphop_showcase.wav";
    const char *midi_csv_path = NULL;
    int kit = 1; /* Default showcase: Dilla Donuts */
    int prog = 0;
    bool has_prog = false;
    double bpm_override = 0.0;
    bool has_bpm = false;
    double swing_override = 0.0;
    bool has_swing = false;
    uint32_t duration_ms = 10000U;
    bool demo_mfx = false;
    bool quiet = false;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        } else if (strcmp(argv[i], "--wav") == 0 && (i + 1) < argc) {
            wav_path = argv[++i];
        } else if (strcmp(argv[i], "--midi-csv") == 0 && (i + 1) < argc) {
            midi_csv_path = argv[++i];
        } else if (strcmp(argv[i], "--kit") == 0 && (i + 1) < argc) {
            kit = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--prog") == 0 && (i + 1) < argc) {
            prog = atoi(argv[++i]);
            has_prog = true;
        } else if (strcmp(argv[i], "--bpm") == 0 && (i + 1) < argc) {
            bpm_override = strtod(argv[++i], NULL);
            has_bpm = true;
        } else if (strcmp(argv[i], "--swing") == 0 && (i + 1) < argc) {
            swing_override = strtod(argv[++i], NULL);
            has_swing = true;
        } else if (strcmp(argv[i], "--duration-ms") == 0 && (i + 1) < argc) {
            duration_ms = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--demo-mfx") == 0) {
            demo_mfx = true;
        } else if (strcmp(argv[i], "--quiet") == 0) {
            quiet = true;
        } else {
            fprintf(stderr, "Unknown argument: %s\n", argv[i]);
            print_usage(argv[0]);
            return 1;
        }
    }

    if (kit < 0 || kit >= (int)SP1_HH_NUM_KITS) {
        fprintf(stderr, "Invalid --kit %d (expected 0..3)\n", kit);
        return 1;
    }
    if (has_prog && (prog < 0 || prog >= (int)SP1_HH_PROG_COUNT)) {
        fprintf(stderr, "Invalid --prog %d (expected 0..%u)\n", prog, SP1_HH_PROG_COUNT - 1U);
        return 1;
    }
    if (has_bpm && (bpm_override < 60.0 || bpm_override > 140.0)) {
        fprintf(stderr, "Invalid --bpm %.2f (expected 60..140)\n", bpm_override);
        return 1;
    }
    if (has_swing && (swing_override < 0.50 || swing_override > 0.70)) {
        fprintf(stderr, "Invalid --swing %.2f (expected 0.50..0.70)\n", swing_override);
        return 1;
    }
    if (duration_ms == 0U || duration_ms > 120000U) {
        fprintf(stderr, "Invalid --duration-ms %u (expected 1..120000)\n", duration_ms);
        return 1;
    }

    const sp1_hal_host_config_t hal_cfg = { wav_path, midi_csv_path, false };
    sp1_hal_host_configure(&hal_cfg);
    if (sp1_hal_init() != 0) {
        fprintf(stderr, "ERROR: sp1_hal_init() failed\n");
        return 1;
    }

    static sp1_hh_seq_t seq;
    static sp1_hh_synth_t synth;
    static sp1_hh_fx_t fx;

    sp1_hh_seq_init(&seq);
    sp1_hh_voices_init(&synth);
    sp1_hh_fx_init(&fx);

    sp1_hh_seq_load_kit(&seq, (uint8_t)kit);
    sp1_hh_voices_load_kit(&synth, (uint8_t)kit);

    if (has_prog) {
        sp1_hh_seq_set_progression(&seq, (sp1_hh_progression_t)prog);
    }
    if (has_bpm) {
        sp1_hh_seq_set_bpm_x100(&seq, (uint32_t)(bpm_override * 100.0 + 0.5));
    }
    if (has_swing) {
        sp1_hh_seq_set_swing(&seq, (float)swing_override);
    }
    sp1_hh_voices_set_bpm(&synth, (float)sp1_hh_seq_get_bpm_x100(&seq) * 0.01f);

    sp1_hh_fx_set_main_params(&fx, 0.52f, 0.50f, 0.22f, 0.28f);
    sp1_hh_fx_set_tape_params(&fx, 0.36f, 0.28f, 0.46f, 0.45f);

    sp1_hh_seq_start(&seq);

    const uint64_t total_frames = ((uint64_t)duration_ms * SP1_AUDIO_SAMPLE_RATE_HZ) / 1000ULL;
    const uint32_t total_blocks = (uint32_t)((total_frames + SP1_AUDIO_BLOCK_FRAMES - 1ULL) /
                                             SP1_AUDIO_BLOCK_FRAMES);

    float dry_l[SP1_AUDIO_BLOCK_FRAMES];
    float dry_r[SP1_AUDIO_BLOCK_FRAMES];
    float send_l[SP1_AUDIO_BLOCK_FRAMES];
    float send_r[SP1_AUDIO_BLOCK_FRAMES];
    float thr_l[SP1_AUDIO_BLOCK_FRAMES];
    float thr_r[SP1_AUDIO_BLOCK_FRAMES];
    float duck[SP1_AUDIO_BLOCK_FRAMES];
    int16_t pcm[SP1_AUDIO_BLOCK_SAMPLES];

    uint32_t total_triggers = 0U;
    int32_t peak_abs = 0;

    for (uint32_t b = 0U; b < total_blocks; ++b) {
        const uint64_t frame = (uint64_t)b * SP1_AUDIO_BLOCK_FRAMES;
        const uint32_t ms = (uint32_t)((frame * 1000ULL) / SP1_AUDIO_SAMPLE_RATE_HZ);

        if (demo_mfx) {
            /* Scale MFX showcase windows proportionally to duration_ms (22-34% Drop,
             * 42-49% Vinyl Brake, 68-75% DJFX Looper, 75-82% Echo Throw). */
            const uint32_t pct = (uint32_t)(((uint64_t)ms * 100ULL) / duration_ms);
            const bool drop  = (pct >= 22U && pct < 34U);
            const bool brake = (pct >= 42U && pct < 49U);
            const bool djfx  = (pct >= 68U && pct < 75U);
            const bool thrw  = (pct >= 75U && pct < 82U);
            sp1_hh_seq_set_drum_drop(&seq, drop);
            sp1_hh_fx_set_live_mfx(&fx, brake, djfx, SP1_HH_DJFX_DIV_1_16, 0.80f, thrw);
        }

        sp1_seq_trigger_event_t trigs[SP1_HH_SEQ_MAX_BLOCK_TRIGGERS];
        const uint32_t n = sp1_hh_seq_process_block(&seq,
                                                    frame,
                                                    SP1_AUDIO_BLOCK_FRAMES,
                                                    trigs,
                                                    SP1_HH_SEQ_MAX_BLOCK_TRIGGERS);
        total_triggers += n;

        sp1_hh_voices_render_block(&synth,
                                   trigs,
                                   n,
                                   dry_l,
                                   dry_r,
                                   send_l,
                                   send_r,
                                   thr_l,
                                   thr_r,
                                   duck,
                                   SP1_AUDIO_BLOCK_FRAMES);

        sp1_hh_fx_process_block(&fx,
                                sp1_hh_seq_get_step_frames(&seq),
                                dry_l,
                                dry_r,
                                send_l,
                                send_r,
                                thr_l,
                                thr_r,
                                duck,
                                NULL,
                                NULL,
                                pcm,
                                SP1_AUDIO_BLOCK_FRAMES);

        for (uint32_t i = 0U; i < SP1_AUDIO_BLOCK_SAMPLES; ++i) {
            const int32_t a = (pcm[i] < 0) ? -(int32_t)pcm[i] : (int32_t)pcm[i];
            if (a > peak_abs) {
                peak_abs = a;
            }
        }
        if (sp1_hal_audio_submit_block(pcm, SP1_AUDIO_BLOCK_FRAMES) != 0) {
            fprintf(stderr, "ERROR: sp1_hal_audio_submit_block() failed at block %u\n", b);
            sp1_hal_shutdown();
            return 3;
        }
    }

    sp1_hh_seq_stop(&seq);
    sp1_hal_shutdown();

    if (!quiet) {
        printf("Rendered takt-hiphop showcase -> %s (kit=%d, bpm=%.2f, swing=%.2f, triggers=%u, peak=%d/32767)\n",
               wav_path,
               kit,
               (double)sp1_hh_seq_get_bpm_x100(&seq) * 0.01,
               (double)seq.swing,
               total_triggers,
               peak_abs);
    }
    return 0;
}
