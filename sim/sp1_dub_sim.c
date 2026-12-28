#include "core/dub_seq.h"
#include "dsp/dub_delay.h"
#include "dsp/dub_voices.h"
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
           "  --kit <0..3>          Dub kit preset (0=Warm Berlin, 1=Underwater, 2=Dubplate, 3=Industrial)\n"
           "  --route <0..4>        Delay routing topology (0=Chain, 1=Parallel, 2=PingPong, 3=Matrix, 4=Isolated)\n"
           "  --bpm <60..180>       Tempo override in BPM\n"
           "  --surface <0..1>      Vinyl crackle + tape hiss level\n"
           "  --duration-ms <ms>    Render duration in milliseconds (default 8000)\n"
           "  --quiet               Suppress summary stdout\n",
           prog);
}

int main(int argc, char **argv) {
    const char *wav_path = "sp1_dub_showcase.wav";
    const char *midi_csv_path = NULL;
    int kit = 0;
    int route = -1;
    double bpm_override = -1.0;
    double surface_override = -1.0;
    uint32_t duration_ms = 8000U;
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
        } else if (strcmp(argv[i], "--route") == 0 && (i + 1) < argc) {
            route = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--bpm") == 0 && (i + 1) < argc) {
            bpm_override = strtod(argv[++i], NULL);
        } else if (strcmp(argv[i], "--surface") == 0 && (i + 1) < argc) {
            surface_override = strtod(argv[++i], NULL);
        } else if (strcmp(argv[i], "--duration-ms") == 0 && (i + 1) < argc) {
            duration_ms = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--quiet") == 0) {
            quiet = true;
        } else {
            fprintf(stderr, "Unknown argument: %s\n", argv[i]);
            print_usage(argv[0]);
            return 1;
        }
    }

    if (kit < 0 || kit >= (int)SP1_DUB_NUM_KITS) {
        fprintf(stderr, "Invalid --kit %d (expected 0..3)\n", kit);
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

    static sp1_dub_seq_t seq;
    static sp1_dub_synth_t synth;
    static sp1_dub_delay_t delay;

    sp1_dub_seq_init(&seq);
    sp1_dub_voices_init(&synth);
    sp1_dub_delay_init(&delay);

    sp1_dub_seq_load_kit(&seq, (uint8_t)kit);
    sp1_dub_voices_load_kit(&synth, (uint8_t)kit);

    static const sp1_dub_route_t k_kit_routes[SP1_DUB_NUM_KITS] = {
        SP1_DUB_ROUTE_CHAIN,
        SP1_DUB_ROUTE_MATRIX,
        SP1_DUB_ROUTE_PING_PONG,
        SP1_DUB_ROUTE_STEREO_PARALLEL
    };
    sp1_dub_delay_set_route(&delay, (route >= 0 && route < (int)SP1_DUB_ROUTE_COUNT)
                                        ? (sp1_dub_route_t)route
                                        : k_kit_routes[kit]);
    sp1_dub_delay_set_params(&delay, 0.62f, 0.58f, 0.38f, 0.56f);
    sp1_dub_delay_set_wow(&delay, 0.30f);

    if (bpm_override >= 60.0 && bpm_override <= 180.0) {
        sp1_dub_seq_set_bpm_x100(&seq, (uint32_t)(bpm_override * 100.0 + 0.5));
    }
    sp1_dub_voices_set_bpm(&synth, (float)sp1_dub_seq_get_bpm_x100(&seq) * 0.01f);

    if (surface_override >= 0.0 && surface_override <= 1.0) {
        sp1_dub_voices_set_surface(&synth, (float)surface_override);
    }

    sp1_dub_seq_start(&seq);

    const uint64_t total_frames = ((uint64_t)duration_ms * SP1_AUDIO_SAMPLE_RATE_HZ) / 1000ULL;
    const uint32_t total_blocks = (uint32_t)((total_frames + SP1_AUDIO_BLOCK_FRAMES - 1ULL) /
                                             SP1_AUDIO_BLOCK_FRAMES);

    float dry_l[SP1_AUDIO_BLOCK_FRAMES];
    float dry_r[SP1_AUDIO_BLOCK_FRAMES];
    float send_l[SP1_AUDIO_BLOCK_FRAMES];
    float send_r[SP1_AUDIO_BLOCK_FRAMES];
    float throw_l[SP1_AUDIO_BLOCK_FRAMES];
    float throw_r[SP1_AUDIO_BLOCK_FRAMES];
    float duck_env[SP1_AUDIO_BLOCK_FRAMES];
    float out_l[SP1_AUDIO_BLOCK_FRAMES];
    float out_r[SP1_AUDIO_BLOCK_FRAMES];
    int16_t pcm[SP1_AUDIO_BLOCK_SAMPLES];

    uint32_t total_trigs = 0U;
    float peak_abs = 0.0f;
    double sum_sq = 0.0;
    uint64_t rendered_samples = 0ULL;

    for (uint32_t b = 0U; b < total_blocks; ++b) {
        const uint64_t frame = (uint64_t)b * SP1_AUDIO_BLOCK_FRAMES;
        const float progress = (total_blocks > 0U) ? ((float)b / (float)total_blocks) : 0.0f;

        /* Musical showcase automation: subtle chord filter sweep + mid-track dub throw */
        const float cutoff = 0.28f + (0.42f * sinf(progress * 3.14159265f));
        sp1_dub_voices_set_voice_param(&synth, SP1_DUB_TRACK_CHORD, 0U, cutoff);
        sp1_dub_delay_set_throw(&delay, (progress >= 0.45f && progress <= 0.56f));

        sp1_seq_trigger_event_t trigs[SP1_DUB_SEQ_MAX_BLOCK_TRIGGERS];
        const uint32_t n_trigs = sp1_dub_seq_process_block(
            &seq, frame, SP1_AUDIO_BLOCK_FRAMES, trigs, SP1_DUB_SEQ_MAX_BLOCK_TRIGGERS);
        total_trigs += n_trigs;

        sp1_dub_voices_render_block(&synth, trigs, n_trigs,
                                    dry_l, dry_r, send_l, send_r,
                                    throw_l, throw_r, duck_env,
                                    SP1_AUDIO_BLOCK_FRAMES);

        sp1_dub_delay_process_block(&delay,
                                    sp1_dub_seq_get_step_frames(&seq),
                                    dry_l, dry_r, send_l, send_r,
                                    throw_l, throw_r, duck_env,
                                    out_l, out_r, pcm,
                                    SP1_AUDIO_BLOCK_FRAMES);

        for (uint32_t i = 0U; i < SP1_AUDIO_BLOCK_FRAMES; ++i) {
            if (!isfinite(out_l[i]) || !isfinite(out_r[i])) {
                fprintf(stderr, "ERROR: non-finite sample at block %u frame %u\n", b, i);
                sp1_hal_shutdown();
                return 2;
            }
            const float al = fabsf(out_l[i]);
            const float ar = fabsf(out_r[i]);
            if (al > peak_abs) { peak_abs = al; }
            if (ar > peak_abs) { peak_abs = ar; }
            sum_sq += ((double)out_l[i] * (double)out_l[i]) + ((double)out_r[i] * (double)out_r[i]);
            rendered_samples += 2ULL;
        }

        if (sp1_hal_audio_submit_block(pcm, SP1_AUDIO_BLOCK_FRAMES) != 0) {
            fprintf(stderr, "ERROR: sp1_hal_audio_submit_block() failed at block %u\n", b);
            sp1_hal_shutdown();
            return 3;
        }
    }

    sp1_dub_seq_stop(&seq);
    sp1_hal_shutdown();

    const double rms = (rendered_samples > 0ULL) ? sqrt(sum_sq / (double)rendered_samples) : 0.0;
    if (!quiet) {
        printf("sp1_dub_sim: wrote %s (%u ms, kit=%d, bpm=%.2f, triggers=%u, peak=%.4f, rms=%.4f)\n",
               wav_path,
               duration_ms,
               kit,
               (double)sp1_dub_seq_get_bpm_x100(&seq) * 0.01,
               total_trigs,
               (double)peak_abs,
               rms);
    }

    if (peak_abs < 0.01f || peak_abs > 1.0001f) {
        fprintf(stderr, "ERROR: unexpected output peak %.6f\n", (double)peak_abs);
        return 4;
    }

    return 0;
}
