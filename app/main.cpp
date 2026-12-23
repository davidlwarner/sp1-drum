#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/input/input.h>
#include <zephyr/logging/log.h>
#include <zephyr/shell/shell.h>
#include <zephyr/usb/usbd.h>
#include <zephyr/usb/class/usbd_midi2.h>
#include <zephyr/usb/bos.h>
#include <hal/nrf_power.h>

extern "C" {
#include <ump_stream_responder.h>
}

#include "AppStateMachine.hpp"
#include "Leds.hpp"
#include "MidiController.hpp"
#include "power/PowerManager.hpp"
#include "system/ResetBreadcrumbs.hpp"
#include "system/Watchdog.hpp"
#include "hal/sp1_hal.h"

LOG_MODULE_REGISTER(main, LOG_LEVEL_INF);

// ── USB composite device (CDC ACM + MIDI) ───────────────────────

#define SP_USB_VID  0x1209
#define SP_USB_PID  0x0001

USBD_DEVICE_DEFINE(sp_usbd,
                   DEVICE_DT_GET(DT_NODELABEL(zephyr_udc0)),
                   SP_USB_VID, SP_USB_PID);

USBD_DESC_LANG_DEFINE(sp_lang);
USBD_DESC_MANUFACTURER_DEFINE(sp_mfr, "Teenage Engineering");
USBD_DESC_PRODUCT_DEFINE(sp_product, "SP-1 MIDI Controller");
USBD_DESC_CONFIG_DEFINE(sp_fs_cfg, "FS Configuration");

USBD_CONFIGURATION_DEFINE(sp_fs_config, 0, 125, &sp_fs_cfg);

static struct usbd_context *init_usb(void) {
    int err;

    printk("USB: adding descriptors\r\n");
    err = usbd_add_descriptor(&sp_usbd, &sp_lang);
    if (err) { printk("USB lang desc: %d\r\n", err); return nullptr; }

    err = usbd_add_descriptor(&sp_usbd, &sp_mfr);
    if (err) { printk("USB mfr desc: %d\r\n", err); return nullptr; }

    err = usbd_add_descriptor(&sp_usbd, &sp_product);
    if (err) { printk("USB product desc: %d\r\n", err); return nullptr; }

    printk("USB: adding FS configuration\r\n");
    err = usbd_add_configuration(&sp_usbd, USBD_SPEED_FS, &sp_fs_config);
    if (err) { printk("USB config: %d\r\n", err); return nullptr; }

    printk("USB: registering all classes\r\n");
    err = usbd_register_all_classes(&sp_usbd, USBD_SPEED_FS, 1, nullptr);
    if (err) { printk("USB register classes: %d\r\n", err); return nullptr; }

    // Composite device: use IAD triple (Misc/0x02/0x01)
    usbd_device_set_code_triple(&sp_usbd, USBD_SPEED_FS,
                                USB_BCC_MISCELLANEOUS, 0x02, 0x01);

    printk("USB: init\r\n");
    err = usbd_init(&sp_usbd);
    if (err) { printk("USB init: %d\r\n", err); return nullptr; }

    printk("USB: enable\r\n");
    err = usbd_enable(&sp_usbd);
    if (err) { printk("USB enable: %d\r\n", err); return nullptr; }

    printk("USB: composite device ready\r\n");
    return &sp_usbd;
}

// ── USB MIDI device from device tree ────────────────────────────

#define USB_MIDI_DT_NODE DT_NODELABEL(usb_midi)
static const struct device *const midi_dev = DEVICE_DT_GET(USB_MIDI_DT_NODE);

// ── Globals ─────────────────────────────────────────────────────

static midi::MidiController g_midi;
static leds::Leds g_leds;
static power::PowerManager g_power;

/* Static RAM: ~808 B sequencer + ~248 B UI mapper + ~520 B synth + ~49,352 B master FX */
static sp1_sequencer_t g_sequencer;
static sp1_ui_mapper_t g_ui_mapper;
static sp1_drum_synth_t g_drum_synth;
static sp1_master_fx_t g_master_fx;
static uint64_t g_audio_frame_counter = 0ULL;
static uint32_t g_audio_ctrl_decim = 0U;
static uint32_t g_led_track_packed = 0U;
static uint32_t g_led_play_packed = 0U;
static uint32_t g_led_frame_seq = 0U; /* even=stable, odd=write in progress */
static uint32_t g_led_tear_count = 0U;
static uint32_t g_led_dup_count = 0U;
static uint32_t g_led_skip_count = 0U;
static uint32_t g_target_volume = SP1_UI_VOLUME_DEFAULT;
static uint32_t g_power_status_packed = 255U;
static uint8_t g_applied_kit_seq = 0U;
static int g_main_wdt_channel = -1;

/* Per-stage DWT CYCCNT profiler (measured per 80-frame sub-block; budget = 106,667 cyc @ 64 MHz) */
struct StagePerf {
    uint64_t sum_ctrl;
    uint64_t sum_seq;
    uint64_t sum_voices;
    uint64_t sum_led;
    uint64_t sum_fx;
    uint64_t sum_total;
    uint32_t blocks;
    uint32_t ctrl_blocks;
    uint32_t led_blocks;
    uint32_t max_ctrl;
    uint32_t max_seq;
    uint32_t max_voices;
    uint32_t max_led;
    uint32_t max_fx;
    uint32_t max_total;
    uint32_t peak_flags; /* bit0=K 1=S 2=H 3=B 4=Siren 5=Stut 6=CtrlTick 7=LedTick 8=Crush 9=DelayWet */
};
static StagePerf g_stage_perf{};
static uint32_t g_stage_perf_seq = 0U; /* even=stable, odd=write in progress */
static uint32_t g_perf_reset_req = 0U; /* 1=reset requested by shell */

/* Compact UI/LED snapshot updated inside g_led_frame_seq seqlock for race-free `leds` shell cmd */
struct LedUiSnap {
    uint8_t mode;
    uint8_t seq_running;
    uint8_t siren_active;
    uint8_t stutter_div;
    uint8_t muted_mask;
    uint8_t focused_track;
    uint8_t meter_style;
    uint8_t pad;
    uint32_t volume_hud_ms;
    uint32_t mode_toast_ms;
    uint32_t battery_toast_ms;
    uint32_t meter_ms;
};
static LedUiSnap g_led_ui_snap{};

static inline uint32_t perf_cyccnt_read(void) {
#if defined(__ARM_ARCH_7EM__)
    return *reinterpret_cast<volatile const uint32_t *>(0xE0001004UL);
#else
    return k_cycle_get_32();
#endif
}

static constexpr uint32_t kAudioCtrlDecimBlocks = 12U; /* 12 * 80 frames = 960 frames = 20 ms (50 Hz) */
static constexpr uint32_t kAudioCtrlCadenceMs = 20U;

/* Static RAM: 4 * 96 * 4 B = 1536 B audio callback float block buffers */
static float g_dsp_main_l[SP1_AUDIO_BLOCK_FRAMES];
static float g_dsp_main_r[SP1_AUDIO_BLOCK_FRAMES];
static float g_dsp_send_l[SP1_AUDIO_BLOCK_FRAMES];
static float g_dsp_send_r[SP1_AUDIO_BLOCK_FRAMES];

// ── 48 kHz Hard-RT Audio Render Callback (96 frames / 2.0 ms) ───

static void sp1_audio_render_cb(int16_t *interleaved_stereo,
                                uint32_t num_frames,
                                void *user_ctx) {
    (void)user_ctx;
    if (interleaved_stereo == nullptr || num_frames == 0U) {
        return;
    }

    const uint32_t block_frames =
        (num_frames > SP1_AUDIO_BLOCK_FRAMES) ? SP1_AUDIO_BLOCK_FRAMES : num_frames;

    /* Stagger UI update (sub-block 1) and LED render (sub-block 7) off downbeat block 0 */
    const bool run_ctrl_tick = (g_audio_ctrl_decim == 1U);
    const bool run_led_tick = (g_audio_ctrl_decim == 7U);
    g_audio_ctrl_decim++;
    if (g_audio_ctrl_decim >= kAudioCtrlDecimBlocks) {
        g_audio_ctrl_decim = 0U;
    }

    const uint32_t cb_t0 = perf_cyccnt_read();
    uint32_t cyc_ctrl = 0U;
    if (run_ctrl_tick) {
        const uint32_t t0 = perf_cyccnt_read();
        const uint32_t pwr_w = __atomic_load_n(&g_power_status_packed, __ATOMIC_ACQUIRE);
        const float batt_norm = static_cast<float>(pwr_w & 0xFFU) * (1.0f / 255.0f);
        const bool charging = (pwr_w & (1U << 8U)) != 0U;
        const bool usb_present = (pwr_w & (1U << 9U)) != 0U;
        sp1_ui_mapper_set_power_state(&g_ui_mapper, batt_norm, charging, usb_present);

        const bool was_running = sp1_seq_is_running(&g_sequencer);
        sp1_controls_snapshot_t snap{};
        sp1_hal_controls_poll(&snap);
        sp1_ui_mapper_update(&g_ui_mapper, &g_sequencer, &snap);
        if (was_running && !sp1_seq_is_running(&g_sequencer)) {
            sp1_drum_voices_release_bass(&g_drum_synth);
        }

        const sp1_ui_dsp_params_t *dsp = sp1_ui_mapper_get_dsp_params(&g_ui_mapper);
        if (dsp != nullptr) {
            if (dsp->kit_change_seq != g_applied_kit_seq) {
                sp1_drum_voices_load_kit(&g_drum_synth, dsp->active_kit);
                g_applied_kit_seq = dsp->kit_change_seq;
            }
            for (uint8_t t = 0U; t < SP1_SEQ_NUM_TRACKS; ++t) {
                for (uint8_t p = 0U; p < SP1_UI_NUM_VOICE_PARAMS; ++p) {
                    sp1_drum_voices_set_voice_param(
                        &g_drum_synth, t, p, dsp->voice_params[t][p]);
                }
                sp1_drum_voices_set_track_mix(&g_drum_synth,
                                              t,
                                              dsp->track_level[t],
                                              dsp->track_pan[t],
                                              dsp->track_delay_send[t],
                                              dsp->track_tone[t]);
            }
            sp1_drum_voices_set_bass_extra(&g_drum_synth,
                                           dsp->bass_wave_blend,
                                           dsp->bass_accent_amt,
                                           dsp->bass_drive);

            sp1_siren_config_t siren_cfg{};
            siren_cfg.gate = dsp->siren_gate;
            siren_cfg.wave = dsp->siren_wave;
            siren_cfg.retrig_seq = dsp->siren_retrig_seq;
            siren_cfg.sweep_to_tune = dsp->siren_sweep_to_tune;
            siren_cfg.lfo_sync = dsp->siren_lfo_sync;
            siren_cfg.tune = dsp->siren_pitch;
            siren_cfg.lfo_rate = dsp->siren_lfo_rate;
            siren_cfg.sweep = dsp->siren_sweep;
            siren_cfg.decay_throw = dsp->siren_delay_send;
            siren_cfg.bpm_x100 = sp1_seq_get_bpm_x100(&g_sequencer);
            sp1_drum_voices_set_siren_ex(&g_drum_synth, &siren_cfg);

            sp1_master_fx_set_dj_filter(&g_master_fx, dsp->dj_filter_pos, dsp->dj_resonance_q);
            sp1_master_fx_set_stutter(
                &g_master_fx, static_cast<sp1_stutter_div_t>(dsp->stutter_div));
            sp1_master_fx_set_bitcrusher(&g_master_fx, dsp->crush_amount);
            sp1_master_fx_set_dub_delay(
                &g_master_fx, dsp->dub_delay_wet, dsp->dub_delay_feedback);
            sp1_master_fx_set_dub_delay_time(
                &g_master_fx, dsp->dub_delay_time, dsp->dub_delay_free_dragging);
            sp1_master_fx_set_siren_throw(
                &g_master_fx, dsp->siren_gate, dsp->siren_delay_send);

            __atomic_store_n(&g_target_volume,
                             static_cast<uint32_t>(dsp->master_volume),
                             __ATOMIC_RELEASE);
        }
        cyc_ctrl = perf_cyccnt_read() - t0;
    }

    const uint32_t seq_t0 = perf_cyccnt_read();
    sp1_seq_trigger_event_t triggers[SP1_SEQ_MAX_BLOCK_TRIGGERS];
    const uint32_t trig_count = sp1_seq_process_block(&g_sequencer,
                                                      g_audio_frame_counter,
                                                      block_frames,
                                                      triggers,
                                                      SP1_SEQ_MAX_BLOCK_TRIGGERS);
    sp1_ui_mapper_on_triggers(&g_ui_mapper, triggers, trig_count);
    const uint32_t cyc_seq = perf_cyccnt_read() - seq_t0;

    uint32_t block_flags = 0U;
    if (g_drum_synth.kick.active) block_flags |= (1U << 0U);
    if (g_drum_synth.snare.active) block_flags |= (1U << 1U);
    if (g_drum_synth.hat.active) block_flags |= (1U << 2U);
    if (g_drum_synth.bass.active) block_flags |= (1U << 3U);
    if (g_drum_synth.siren.gate || g_drum_synth.siren.active) block_flags |= (1U << 4U);
    for (uint32_t i = 0U; i < trig_count; ++i) {
        if (triggers[i].track < SP1_SEQ_NUM_TRACKS) {
            block_flags |= (1U << triggers[i].track);
        }
    }
    if (g_ui_mapper.dsp.stutter_div != 0U) block_flags |= (1U << 5U);
    if (run_ctrl_tick) block_flags |= (1U << 6U);
    if (run_led_tick) block_flags |= (1U << 7U);
    if (g_ui_mapper.dsp.crush_amount > 0.01f) block_flags |= (1U << 8U);
    if (g_ui_mapper.dsp.dub_delay_wet > 0.01f) block_flags |= (1U << 9U);

    const uint32_t vox_t0 = perf_cyccnt_read();
    sp1_drum_voices_render_block(&g_drum_synth,
                                 triggers,
                                 trig_count,
                                 g_dsp_main_l,
                                 g_dsp_main_r,
                                 g_dsp_send_l,
                                 g_dsp_send_r,
                                 block_frames);
    const uint32_t cyc_voices = perf_cyccnt_read() - vox_t0;

    uint32_t cyc_led = 0U;
    if (run_led_tick) {
        const uint32_t led_t0 = perf_cyccnt_read();
        sp1_ui_mapper_set_siren_visual(
            &g_ui_mapper, sp1_drum_voices_get_siren_lfo_level(&g_drum_synth));
        sp1_led_frame_t led_frame{};
        sp1_ui_mapper_render_leds(&g_ui_mapper, &g_sequencer, kAudioCtrlCadenceMs, &led_frame);
        const uint32_t track_w =
            static_cast<uint32_t>(led_frame.track[0]) |
            (static_cast<uint32_t>(led_frame.track[1]) << 8U) |
            (static_cast<uint32_t>(led_frame.track[2]) << 16U) |
            (static_cast<uint32_t>(led_frame.track[3]) << 24U);
        const uint32_t play_w =
            static_cast<uint32_t>(led_frame.play[0]) |
            (static_cast<uint32_t>(led_frame.play[1]) << 8U) |
            (static_cast<uint32_t>(led_frame.play[2]) << 16U) |
            (static_cast<uint32_t>(led_frame.play[3]) << 24U);
        uint8_t muted_mask = 0U;
        for (uint8_t t = 0U; t < SP1_SEQ_NUM_TRACKS; ++t) {
            if (sp1_seq_is_track_muted(&g_sequencer, t)) {
                muted_mask |= static_cast<uint8_t>(1U << t);
            }
        }
        const LedUiSnap ui_snap = {
            static_cast<uint8_t>(g_ui_mapper.mode),
            sp1_seq_is_running(&g_sequencer) ? static_cast<uint8_t>(1U) : static_cast<uint8_t>(0U),
            g_ui_mapper.siren_active ? static_cast<uint8_t>(1U) : static_cast<uint8_t>(0U),
            g_ui_mapper.dsp.stutter_div,
            muted_mask,
            g_ui_mapper.focused_track,
            static_cast<uint8_t>(g_ui_mapper.meter_style),
            0U,
            g_ui_mapper.volume_hud_ms,
            g_ui_mapper.mode_toast_ms,
            g_ui_mapper.battery_toast_ms,
            g_ui_mapper.meter_ms,
        };
        const uint32_t s = __atomic_load_n(&g_led_frame_seq, __ATOMIC_RELAXED);
        __atomic_store_n(&g_led_frame_seq, s + 1U, __ATOMIC_RELEASE); /* odd = writing */
        __atomic_store_n(&g_led_track_packed, track_w, __ATOMIC_RELEASE);
        __atomic_store_n(&g_led_play_packed, play_w, __ATOMIC_RELEASE);
        g_led_ui_snap = ui_snap;
        __atomic_store_n(&g_led_frame_seq, s + 2U, __ATOMIC_RELEASE); /* even = stable */
        cyc_led = perf_cyccnt_read() - led_t0;
    }

    const uint32_t fx_t0 = perf_cyccnt_read();
    const uint32_t step_16th_frames =
        sp1_clock_get_step_frames(sp1_seq_clock_const(&g_sequencer));
    sp1_master_fx_process_block(&g_master_fx,
                                step_16th_frames,
                                g_dsp_main_l,
                                g_dsp_main_r,
                                g_dsp_send_l,
                                g_dsp_send_r,
                                interleaved_stereo,
                                block_frames);
    const uint32_t cyc_fx = perf_cyccnt_read() - fx_t0;
    const uint32_t cyc_total = perf_cyccnt_read() - cb_t0;

    const uint32_t ps = __atomic_load_n(&g_stage_perf_seq, __ATOMIC_RELAXED);
    __atomic_store_n(&g_stage_perf_seq, ps + 1U, __ATOMIC_RELEASE); /* odd = writing */
    if (__atomic_exchange_n(&g_perf_reset_req, 0U, __ATOMIC_ACQUIRE) != 0U) {
        g_stage_perf = StagePerf{};
    }
    g_stage_perf.blocks++;
    g_stage_perf.sum_seq += cyc_seq;
    g_stage_perf.sum_voices += cyc_voices;
    g_stage_perf.sum_fx += cyc_fx;
    g_stage_perf.sum_total += cyc_total;
    if (run_ctrl_tick) {
        g_stage_perf.ctrl_blocks++;
        g_stage_perf.sum_ctrl += cyc_ctrl;
        if (cyc_ctrl > g_stage_perf.max_ctrl) g_stage_perf.max_ctrl = cyc_ctrl;
    }
    if (run_led_tick) {
        g_stage_perf.led_blocks++;
        g_stage_perf.sum_led += cyc_led;
        if (cyc_led > g_stage_perf.max_led) g_stage_perf.max_led = cyc_led;
    }
    if (cyc_seq > g_stage_perf.max_seq) g_stage_perf.max_seq = cyc_seq;
    if (cyc_voices > g_stage_perf.max_voices) g_stage_perf.max_voices = cyc_voices;
    if (cyc_fx > g_stage_perf.max_fx) g_stage_perf.max_fx = cyc_fx;
    if (cyc_total > g_stage_perf.max_total) {
        g_stage_perf.max_total = cyc_total;
        g_stage_perf.peak_flags = block_flags;
    }
    __atomic_store_n(&g_stage_perf_seq, ps + 2U, __ATOMIC_RELEASE); /* even = stable */

    g_audio_frame_counter += static_cast<uint64_t>(block_frames);
}

// ── UMP Stream Responder ────────────────────────────────────────

static const struct ump_endpoint_dt_spec ump_ep_dt =
    UMP_ENDPOINT_DT_SPEC_GET(USB_MIDI_DT_NODE);

static const struct ump_stream_responder_cfg responder_cfg =
    UMP_STREAM_RESPONDER(midi_dev, usbd_midi_send, &ump_ep_dt);

// ── USB MIDI callbacks ──────────────────────────────────────────

static void on_midi_rx(const struct device*, const struct midi_ump ump) {
    if (UMP_MT(ump) == UMP_MT_UMP_STREAM) {
        ump_stream_respond(&responder_cfg, ump);
        return;
    }
    sp1_hal_midi_on_rx_ump32(ump.data[0]);
    g_midi.on_rx(ump);
}

static void on_midi_ready(const struct device*, const bool ready) {
    LOG_INF("USB MIDI %s", ready ? "ready" : "disconnected");
    g_midi.ready.store(ready, std::memory_order_relaxed);
    sp1_hal_midi_set_ready(ready);
}

static const struct usbd_midi_ops midi_ops = {
    .rx_packet_cb = on_midi_rx,
    .ready_cb = on_midi_ready,
};

// ── Input subsystem callback (buttons → HAL controls & MIDI) ────

static bool map_input_key_to_sp1_btn(uint16_t code, sp1_button_id_t *out) {
    switch (code) {
    case INPUT_KEY_1:           *out = SP1_BTN_TRACK_1;  return true;
    case INPUT_KEY_2:           *out = SP1_BTN_TRACK_2;  return true;
    case INPUT_KEY_3:           *out = SP1_BTN_TRACK_3;  return true;
    case INPUT_KEY_4:           *out = SP1_BTN_TRACK_4;  return true;
    case INPUT_KEY_PLAY:        *out = SP1_BTN_PLAY;     return true;
    case INPUT_KEY_BACK:        *out = SP1_BTN_RWD;      return true;
    case INPUT_KEY_VOLUMEDOWN:  *out = SP1_BTN_VOL_DOWN; return true;
    case INPUT_KEY_FASTFORWARD: *out = SP1_BTN_FWD;      return true;
    case INPUT_KEY_VOLUMEUP:    *out = SP1_BTN_VOL_UP;   return true;
    case INPUT_KEY_MENU:        *out = SP1_BTN_FN;       return true;
    default:                    return false;
    }
}

static void on_input_event(struct input_event *evt, void*) {
    if (evt == nullptr || evt->type != INPUT_EV_KEY || evt->code == INPUT_KEY_RESERVED) {
        return;
    }

    const bool pressed = (evt->value != 0);

    sp1_button_id_t hal_btn = SP1_BTN_TRACK_1;
    if (map_input_key_to_sp1_btn(evt->code, &hal_btn)) {
        sp1_hal_controls_on_button_event(hal_btn, pressed);
    } else if (!k_is_in_isr()) {
        LOG_INF("Input unmapped key code=%u val=%d",
                static_cast<unsigned int>(evt->code),
                static_cast<int>(evt->value));
    }
}
INPUT_CALLBACK_DEFINE(NULL, on_input_event, NULL);

// ── main ────────────────────────────────────────────────────────

BUILD_ASSERT(!IS_ENABLED(CONFIG_CDC_ACM_SERIAL_INITIALIZE_AT_BOOT),
             "sp1-drum owns the single composite USBD context; do not pass "
             "-DSNIPPET=cdc-acm-console (it enables CDC_ACM_SERIAL_INITIALIZE_AT_BOOT "
             "and duplicates cdc_acm_uart0). Build without -DSNIPPET=cdc-acm-console.");

static void run_boot_led_sweep(int wdt_channel) {
    // Immediate visual proof on hardware that the MCU booted past the SP-1
    // bootloader (0x00000..0x1FFFF) and reached main(), before USB or audio init.
    g_leds.all_off();
    for (int i = 0; i < leds::kNumTrack; ++i) {
        g_leds.set_track(i, 220U);
        core::watchdog::feed(wdt_channel);
        k_msleep(40);
        g_leds.set_track(i, 40U);
    }
    for (int i = 0; i < leds::kNumPlay; ++i) {
        g_leds.set_play(i, 220U);
        core::watchdog::feed(wdt_channel);
        k_msleep(40);
        g_leds.set_play(i, 40U);
    }
    std::array<uint8_t, leds::kNumTotal> pulse{};
    pulse.fill(180U);
    g_leds.set_all(pulse);
    core::watchdog::feed(wdt_channel);
    k_msleep(80);
    g_leds.all_off();
    core::watchdog::feed(wdt_channel);
}

static bool start_sp1_runtime(void) {
    // Boot stopped: wait for the user to press Play before advancing steps.

    // Seed initial LED frame immediately so hardware shows stopped sequencer state.
    {
        sp1_led_frame_t init_leds{};
        sp1_ui_mapper_render_leds(&g_ui_mapper, &g_sequencer, 0U, &init_leds);
        const uint32_t track_w =
            static_cast<uint32_t>(init_leds.track[0]) |
            (static_cast<uint32_t>(init_leds.track[1]) << 8U) |
            (static_cast<uint32_t>(init_leds.track[2]) << 16U) |
            (static_cast<uint32_t>(init_leds.track[3]) << 24U);
        const uint32_t play_w =
            static_cast<uint32_t>(init_leds.play[0]) |
            (static_cast<uint32_t>(init_leds.play[1]) << 8U) |
            (static_cast<uint32_t>(init_leds.play[2]) << 16U) |
            (static_cast<uint32_t>(init_leds.play[3]) << 24U);
        __atomic_store_n(&g_led_track_packed, track_w, __ATOMIC_RELEASE);
        __atomic_store_n(&g_led_play_packed, play_w, __ATOMIC_RELEASE);
        sp1_hal_leds_set_frame(&init_leds);
    }
    if (g_main_wdt_channel >= 0) {
        core::watchdog::feed(g_main_wdt_channel);
    }
    core::watchdog::feed();

    bool audio_active = false;
    if (sp1_hal_audio_init(sp1_audio_render_cb, nullptr) < 0) {
        LOG_WRN("SP-1 Audio HAL init failed; continuing with live UI/LEDs");
    } else if (sp1_hal_audio_start() < 0) {
        LOG_WRN("SP-1 Audio HAL start failed; continuing with live UI/LEDs");
    } else {
        audio_active = true;
        LOG_INF("48 kHz I2S0 EasyDMA audio streaming active");
    }
    if (g_main_wdt_channel >= 0) {
        core::watchdog::feed(g_main_wdt_channel);
    }
    core::watchdog::feed();
    return audio_active;
}

int main(void) {
    core::reset_breadcrumbs::capture_early();
    core::reset_breadcrumbs::clear_live_markers();

    core::watchdog::start();
    const int main_wdt = core::watchdog::register_channel("main", 5000);
    g_main_wdt_channel = main_wdt;
    core::watchdog::feed(main_wdt);

    // ── LEDs & Power Monitor FIRST ──────────────────────────────
    g_leds.track[0] = PWM_DT_SPEC_GET(DT_NODELABEL(led_track_1));
    g_leds.track[1] = PWM_DT_SPEC_GET(DT_NODELABEL(led_track_2));
    g_leds.track[2] = PWM_DT_SPEC_GET(DT_NODELABEL(led_track_3));
    g_leds.track[3] = PWM_DT_SPEC_GET(DT_NODELABEL(led_track_4));
    g_leds.play[0] = PWM_DT_SPEC_GET(DT_NODELABEL(led_play_1));
    g_leds.play[1] = PWM_DT_SPEC_GET(DT_NODELABEL(led_play_2));
    g_leds.play[2] = PWM_DT_SPEC_GET(DT_NODELABEL(led_play_3));
    g_leds.play[3] = PWM_DT_SPEC_GET(DT_NODELABEL(led_play_4));
    g_leds.all_off();

    g_power.init();
    core::watchdog::feed(main_wdt);

    // Skip the boot LED sweep when waking on battery from SYSTEM_OFF via Function;
    // STATE_IDLE will animate the 1.5 s hold-to-power-on Play 1..4 LED fill instead.
    if (!(g_power.woke_from_system_off() && !g_power.is_external_power_present())) {
        run_boot_led_sweep(main_wdt);
    }

    LOG_INF("SP-1 Euclidean Drum Machine Booting...");

    // ── MIDI controller (register ops before enabling USB) ──────
    g_midi.midi_dev = midi_dev;
    g_midi.track_led_pwm = nullptr;

    if (device_is_ready(midi_dev)) {
        usbd_midi_set_ops(midi_dev, &midi_ops);
        LOG_INF("USB MIDI configured");
    } else {
        LOG_ERR("MIDI device not ready");
    }
    core::watchdog::feed(main_wdt);

    // ── USB composite device (CDC ACM console + MIDI) ───────────
    if (init_usb() == nullptr) {
        LOG_ERR("USB init failed");
    } else {
        LOG_INF("USB composite device ready (CDC ACM + MIDI)");
    }
    core::watchdog::feed(main_wdt);

    // ── Portable SP-1 Core, 4-Voice Drum Synth, Master FX & HAL ─
    if (sp1_hal_init() < 0) {
        LOG_WRN("SP-1 HAL init returned error");
    }
    sp1_seq_init(&g_sequencer);
    sp1_ui_mapper_init(&g_ui_mapper);
    sp1_drum_voices_init(&g_drum_synth);
    sp1_master_fx_init(&g_master_fx);
    g_audio_frame_counter = 0ULL;
    g_audio_ctrl_decim = 0U;
    g_applied_kit_seq = 0U;
    __atomic_store_n(&g_target_volume, SP1_UI_VOLUME_DEFAULT, __ATOMIC_RELEASE);
    __atomic_store_n(&g_power_status_packed, 255U, __ATOMIC_RELEASE);
    core::watchdog::feed(main_wdt);

    // ── Start HSM (always reached; STATE_IDLE gates battery SYSTEM_OFF wake) ─
    app::AppMachine machine{};
    machine.midi = &g_midi;
    machine.leds = &g_leds;
    machine.power = &g_power;
    machine.seq = &g_sequencer;
    machine.ui = &g_ui_mapper;
    machine.synth = &g_drum_synth;
    machine.fx = &g_master_fx;
    machine.led_track_packed = &g_led_track_packed;
    machine.led_play_packed = &g_led_play_packed;
    machine.led_frame_seq = &g_led_frame_seq;
    machine.led_tear_count = &g_led_tear_count;
    machine.led_dup_count = &g_led_dup_count;
    machine.led_skip_count = &g_led_skip_count;
    machine.target_volume = &g_target_volume;
    machine.power_status_packed = &g_power_status_packed;
    machine.start_runtime = start_sp1_runtime;
    machine.main_watchdog_channel = main_wdt;
    machine.audio_active = false;
    machine.runtime_started = false;
    machine.applied_volume = SP1_UI_VOLUME_DEFAULT;

    LOG_INF("Boot init complete, entering standalone HSM");
    app::run(machine);

    return 0;
}

// ── Diagnostic Shell Commands (`perf` & `leds`) ─────────────────

static int cmd_perf_show(const struct shell *sh, size_t argc, char **argv) {
    (void)argc;
    (void)argv;

    StagePerf p{};
    bool ok = false;
    for (uint32_t attempt = 0U; attempt < 5U; ++attempt) {
        const uint32_t s0 = __atomic_load_n(&g_stage_perf_seq, __ATOMIC_ACQUIRE);
        if ((s0 & 1U) != 0U) {
            continue;
        }
        p = g_stage_perf;
        const uint32_t s1 = __atomic_load_n(&g_stage_perf_seq, __ATOMIC_ACQUIRE);
        if (s0 == s1) {
            ok = true;
            break;
        }
    }
    if (!ok) {
        shell_print(sh, "perf snapshot busy, retry");
        return -EAGAIN;
    }

    const uint32_t blk = (p.blocks > 0U) ? p.blocks : 1U;
    const uint32_t cblk = (p.ctrl_blocks > 0U) ? p.ctrl_blocks : 1U;
    const uint32_t lblk = (p.led_blocks > 0U) ? p.led_blocks : 1U;

    const uint32_t avg_seq = static_cast<uint32_t>(p.sum_seq / blk);
    const uint32_t avg_vox = static_cast<uint32_t>(p.sum_voices / blk);
    const uint32_t avg_fx  = static_cast<uint32_t>(p.sum_fx / blk);
    const uint32_t avg_tot = static_cast<uint32_t>(p.sum_total / blk);
    const uint32_t avg_ctl = (p.ctrl_blocks > 0U) ? static_cast<uint32_t>(p.sum_ctrl / cblk) : 0U;
    const uint32_t avg_led = (p.led_blocks > 0U) ? static_cast<uint32_t>(p.sum_led / lblk) : 0U;

    /* 80 frames @ 48 kHz = 1.667 ms => 106,667 cycles @ 64 MHz */
    constexpr uint32_t kSubBudget = 106667U;
    const unsigned int avg_pct =
        static_cast<unsigned int>((static_cast<uint64_t>(avg_tot) * 100ULL) / kSubBudget);
    const unsigned int max_pct =
        static_cast<unsigned int>((static_cast<uint64_t>(p.max_total) * 100ULL) / kSubBudget);

    shell_print(sh, "Sub-block (80f, budget=%u cyc @ 64MHz, blocks=%u):",
                static_cast<unsigned int>(kSubBudget), static_cast<unsigned int>(p.blocks));
    shell_print(sh, "  ctrl  avg=%6u max=%6u",
                static_cast<unsigned int>(avg_ctl), static_cast<unsigned int>(p.max_ctrl));
    shell_print(sh, "  seq   avg=%6u max=%6u",
                static_cast<unsigned int>(avg_seq), static_cast<unsigned int>(p.max_seq));
    shell_print(sh, "  voice avg=%6u max=%6u",
                static_cast<unsigned int>(avg_vox), static_cast<unsigned int>(p.max_voices));
    shell_print(sh, "  led   avg=%6u max=%6u",
                static_cast<unsigned int>(avg_led), static_cast<unsigned int>(p.max_led));
    shell_print(sh, "  fx    avg=%6u max=%6u",
                static_cast<unsigned int>(avg_fx),  static_cast<unsigned int>(p.max_fx));
    shell_print(sh, "  TOTAL avg=%6u (%u%%) max=%6u (%u%%)",
                static_cast<unsigned int>(avg_tot), avg_pct,
                static_cast<unsigned int>(p.max_total), max_pct);

    const unsigned int f = static_cast<unsigned int>(p.peak_flags);
    shell_print(sh, "  peak_flags=0x%03x [K=%u S=%u H=%u B=%u Siren=%u Stut=%u Ctrl=%u Led=%u Crsh=%u Dly=%u]",
                f,
                (f >> 0U) & 1U, (f >> 1U) & 1U, (f >> 2U) & 1U, (f >> 3U) & 1U, (f >> 4U) & 1U,
                (f >> 5U) & 1U, (f >> 6U) & 1U, (f >> 7U) & 1U, (f >> 8U) & 1U, (f >> 9U) & 1U);

    sp1_audio_cycle_stats_t cs{};
    sp1_hal_audio_get_cycle_stats(&cs);
    uint32_t slab_to = 0U, i2s_eio = 0U, i2s_oth = 0U, over100 = 0U;
    uint32_t win_max = 0U, max_gap_us = 0U, saadc_max_us = 0U, saadc_to = 0U, saadc_n = 0U;
    sp1_hal_zephyr_get_diag(&slab_to, &i2s_eio, &i2s_oth, &over100, &win_max,
                            &max_gap_us, &saadc_max_us, &saadc_to, &saadc_n, false);
    shell_print(sh, "I2S/DMA: underruns=%u (eio=%u other=%u slab_to=%u ov100=%u) wmax=%u gap=%uus",
                static_cast<unsigned int>(cs.underrun_count),
                static_cast<unsigned int>(i2s_eio),
                static_cast<unsigned int>(i2s_oth),
                static_cast<unsigned int>(slab_to),
                static_cast<unsigned int>(over100),
                static_cast<unsigned int>(win_max),
                static_cast<unsigned int>(max_gap_us));
    shell_print(sh, "SAADC: scans=%u max=%uus timeouts=%u",
                static_cast<unsigned int>(saadc_n),
                static_cast<unsigned int>(saadc_max_us),
                static_cast<unsigned int>(saadc_to));
    shell_print(sh, "LEDs: tears=%u skips=%u dups=%u seq=%u",
                static_cast<unsigned int>(__atomic_load_n(&g_led_tear_count, __ATOMIC_RELAXED)),
                static_cast<unsigned int>(__atomic_load_n(&g_led_skip_count, __ATOMIC_RELAXED)),
                static_cast<unsigned int>(__atomic_load_n(&g_led_dup_count, __ATOMIC_RELAXED)),
                static_cast<unsigned int>(__atomic_load_n(&g_led_frame_seq, __ATOMIC_RELAXED)));
    return 0;
}

static int cmd_perf_reset(const struct shell *sh, size_t argc, char **argv) {
    (void)argc;
    (void)argv;
    __atomic_store_n(&g_perf_reset_req, 1U, __ATOMIC_RELEASE);
    __atomic_store_n(&g_led_tear_count, 0U, __ATOMIC_RELAXED);
    __atomic_store_n(&g_led_dup_count, 0U, __ATOMIC_RELAXED);
    __atomic_store_n(&g_led_skip_count, 0U, __ATOMIC_RELAXED);
    sp1_hal_audio_reset_cycle_stats();
    sp1_hal_zephyr_reset_diag();
    shell_print(sh, "perf counters reset");
    return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(sub_perf,
    SHELL_CMD(reset, NULL, "Reset perf, cycle, I2S, SAADC, and LED diag counters", cmd_perf_reset),
    SHELL_SUBCMD_SET_END
);
SHELL_CMD_REGISTER(perf, &sub_perf, "Show per-stage DSP/I2S/SAADC/LED telemetry", cmd_perf_show);

static int cmd_leds_show(const struct shell *sh, size_t argc, char **argv) {
    (void)argc;
    (void)argv;

    uint32_t track_w = 0U;
    uint32_t play_w = 0U;
    uint32_t seq_v = 0U;
    LedUiSnap ui{};
    bool ok = false;
    for (uint32_t attempt = 0U; attempt < 5U; ++attempt) {
        const uint32_t s0 = __atomic_load_n(&g_led_frame_seq, __ATOMIC_ACQUIRE);
        if ((s0 & 1U) != 0U) {
            continue;
        }
        track_w = __atomic_load_n(&g_led_track_packed, __ATOMIC_ACQUIRE);
        play_w = __atomic_load_n(&g_led_play_packed, __ATOMIC_ACQUIRE);
        ui = g_led_ui_snap;
        const uint32_t s1 = __atomic_load_n(&g_led_frame_seq, __ATOMIC_ACQUIRE);
        if (s0 == s1) {
            seq_v = s0;
            ok = true;
            break;
        }
    }
    if (!ok) {
        shell_print(sh, "leds snapshot busy, retry");
        return -EAGAIN;
    }

    shell_print(sh, "mode=%u seq=%s siren=%u stut=%u muted=0x%x focus=%u",
                static_cast<unsigned int>(ui.mode),
                (ui.seq_running != 0U) ? "PLAY" : "STOP",
                static_cast<unsigned int>(ui.siren_active),
                static_cast<unsigned int>(ui.stutter_div),
                static_cast<unsigned int>(ui.muted_mask),
                static_cast<unsigned int>(ui.focused_track));
    shell_print(sh, "overlays: vol_ms=%u mode_ms=%u batt_ms=%u meter=%u(%ums)",
                static_cast<unsigned int>(ui.volume_hud_ms),
                static_cast<unsigned int>(ui.mode_toast_ms),
                static_cast<unsigned int>(ui.battery_toast_ms),
                static_cast<unsigned int>(ui.meter_style),
                static_cast<unsigned int>(ui.meter_ms));
    shell_print(sh, "track=[%u,%u,%u,%u] play=[%u,%u,%u,%u] seq=%u tears=%u skips=%u dups=%u",
                static_cast<unsigned int>(track_w & 0xFFU),
                static_cast<unsigned int>((track_w >> 8U) & 0xFFU),
                static_cast<unsigned int>((track_w >> 16U) & 0xFFU),
                static_cast<unsigned int>((track_w >> 24U) & 0xFFU),
                static_cast<unsigned int>(play_w & 0xFFU),
                static_cast<unsigned int>((play_w >> 8U) & 0xFFU),
                static_cast<unsigned int>((play_w >> 16U) & 0xFFU),
                static_cast<unsigned int>((play_w >> 24U) & 0xFFU),
                static_cast<unsigned int>(seq_v),
                static_cast<unsigned int>(__atomic_load_n(&g_led_tear_count, __ATOMIC_RELAXED)),
                static_cast<unsigned int>(__atomic_load_n(&g_led_skip_count, __ATOMIC_RELAXED)),
                static_cast<unsigned int>(__atomic_load_n(&g_led_dup_count, __ATOMIC_RELAXED)));
    int16_t f_last[SP1_NUM_FADERS] = { 0 };
    int16_t f_min[SP1_NUM_FADERS] = { 0 };
    int16_t f_max[SP1_NUM_FADERS] = { 0 };
    sp1_hal_zephyr_get_fader_stats(f_last, f_min, f_max);
    shell_print(sh, "faders: raw=[%d,%d,%d,%d] span=[%d,%d,%d,%d]",
                static_cast<int>(f_last[0]), static_cast<int>(f_last[1]),
                static_cast<int>(f_last[2]), static_cast<int>(f_last[3]),
                static_cast<int>(f_max[0] - f_min[0]), static_cast<int>(f_max[1] - f_min[1]),
                static_cast<int>(f_max[2] - f_min[2]), static_cast<int>(f_max[3] - f_min[3]));
    return 0;
}
SHELL_CMD_REGISTER(leds, NULL, "Dump active UI mode, overlays, PWM levels, and sync counters", cmd_leds_show);

static int cmd_faders_show(const struct shell *sh, size_t argc, char **argv) {
    (void)argc;
    (void)argv;
    int16_t f_last[SP1_NUM_FADERS] = { 0 };
    int16_t f_min[SP1_NUM_FADERS] = { 0 };
    int16_t f_max[SP1_NUM_FADERS] = { 0 };
    sp1_hal_zephyr_get_fader_stats(f_last, f_min, f_max);
    for (uint8_t i = 0U; i < SP1_NUM_FADERS; ++i) {
        shell_print(sh, "F%u: last=%4d min=%4d max=%4d span=%4d",
                    static_cast<unsigned int>(i + 1U),
                    static_cast<int>(f_last[i]),
                    static_cast<int>(f_min[i]),
                    static_cast<int>(f_max[i]),
                    static_cast<int>(f_max[i] - f_min[i]));
    }
    return 0;
}
SHELL_CMD_REGISTER(faders, NULL, "Show raw SAADC fader last/min/max/span (reset via perf reset)", cmd_faders_show);
