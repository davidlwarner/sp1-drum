#include "AppStateMachine.hpp"
#include "power/PowerManager.hpp"
#include "system/ResetBreadcrumbs.hpp"
#include "system/Watchdog.hpp"
#include "hal/sp1_hal.h"

#include <zephyr/logging/log.h>
#include <zephyr/sys/poweroff.h>

LOG_MODULE_REGISTER(app_hsm, LOG_LEVEL_INF);

namespace app {
namespace {

constexpr int kPollCadenceMs = 20;
constexpr int64_t kFnHoldPowerOnMs = 1500;    // 1.5 second hold to power on from SYSTEM_OFF / standby
constexpr int64_t kWakeHoldGraceMs = 60;      // 60 ms GPIO startup grace/debounce window
constexpr int64_t kFnHoldShutdownMs = 3000;   // 3 second hold to shut down
constexpr int64_t kFnReleaseStableMs = 40;    // 40 ms release debounce before sys_poweroff / standby
constexpr int64_t kBootReportDelayMs = 2000;  // ~2 s delay in STATE_RUNNING for USB-C CDC ACM enum
constexpr int64_t kHeartbeatIntervalMs = 5000; // 5 s stack-watermark & audio-health heartbeat
constexpr uint32_t kShutdownReleaseDebounceMs = 100U; // 100 ms bounce immunity on P0.27 during 3 s hold
constexpr uint8_t kRoutingPollDividerTicks = 10U;  // 10 * 20 ms = 200 ms jack-detect poll

void feed(AppMachine& m) {
    core::watchdog::feed(m.main_watchdog_channel);
    if (m.power != nullptr) {
        m.power->feed_watchdog();
    } else {
        core::watchdog::feed();
    }
}

void render_wake_hold_progress(leds::Leds* leds, int64_t elapsed_ms) {
    if (leds == nullptr) {
        return;
    }
    const int64_t clamped =
        (elapsed_ms < 0) ? 0 : ((elapsed_ms > kFnHoldPowerOnMs) ? kFnHoldPowerOnMs : elapsed_ms);
    uint32_t scaled = static_cast<uint32_t>((clamped * 1020) / kFnHoldPowerOnMs);
    if (scaled < 48U) {
        scaled = 48U;  // Immediate visible Play 1 LED confirmation on wake
    }
    for (int i = 0; i < leds::kNumTrack; ++i) {
        leds->set_track(i, 0U);
    }
    uint32_t rem = (scaled > 1020U) ? 1020U : scaled;
    for (int i = 0; i < leds::kNumPlay; ++i) {
        const uint8_t level = (rem >= 255U) ? 255U : static_cast<uint8_t>(rem);
        rem -= level;
        leds->set_play(i, level);
    }
}

void abort_wake_to_system_off(AppMachine& m) {
    LOG_INF("SP-1 Drum Machine: Function released early (< 1.5 s) — returning to SYSTEM_OFF");
    if (m.leds != nullptr) {
        m.leds->all_off();
    }
    sp1_hal_shutdown();
    if (m.power != nullptr) {
        m.power->prepare_for_system_off();
    }
    sys_poweroff();
    LOG_ERR("sys_poweroff() returned during early wake abort");
    k_sleep(K_FOREVER);
}

/// Returns true if Function button (P0.27) has been held for 3.0 s (with 100 ms release-bounce immunity).
bool check_fn_hold_shutdown(AppMachine& m) {
    if (m.power == nullptr) {
        return false;
    }

    static bool s_prev_logged_pressed = false;
    static int64_t s_edge_down_ms = 0;

    const bool pressed = m.power->function_button_pressed();
    const int64_t now_ms = k_uptime_get();
    if (pressed != s_prev_logged_pressed) {
        s_prev_logged_pressed = pressed;
        if (pressed) {
            s_edge_down_ms = now_ms;
            LOG_INF("Function (P0.27): DOWN (wait_rel=%u)",
                    m.power_hold.wait_for_release ? 1U : 0U);
        } else {
            LOG_INF("Function (P0.27): UP (held=%lld ms, hold_acc=%u ms)",
                    static_cast<long long>(now_ms - s_edge_down_ms),
                    static_cast<unsigned int>(m.power_hold.hold_elapsed_ms));
        }
    }
    m.fn_was_pressed = pressed;

    if (m.seq != nullptr && sp1_seq_is_running(m.seq)) {
        /* During playback, holding Function gates on the Dub Siren instead of powering off.
         * Keep wait_for_release armed if Function is down so stopping requires a fresh hold. */
        sp1_ui_power_hold_init(&m.power_hold, pressed);
        return false;
    }

    return sp1_ui_power_hold_update(&m.power_hold,
                                    pressed,
                                    static_cast<uint32_t>(kPollCadenceMs),
                                    static_cast<uint32_t>(kFnHoldShutdownMs),
                                    kShutdownReleaseDebounceMs);
}

}  // namespace

// ── Idle: 1.5 s hold-to-power-on gate on battery SYSTEM_OFF GPIO wake ──

static void idle_entry(void* o) {
    auto& m = smf::ctx<AppMachine>(o);
    m.wake_hold_required = false;
    m.wake_hold_start_ms = 0;

    if (m.power != nullptr) {
        m.power->refresh_usb_power_state();
        const bool woke_from_off = m.power->consume_system_off_gpio_wake();
        const bool vbus_present = m.power->is_external_power_present();

        if (woke_from_off && !vbus_present) {
            m.wake_hold_required = true;
            m.wake_hold_start_ms = k_uptime_get();
            sp1_ui_power_hold_init(&m.standby_wake_hold, false);
            // Immediately light Play 1 LED so user sees confirmation that Function woke the MCU.
            render_wake_hold_progress(m.leds, 0);
            LOG_INF("SP-1 Drum Machine: SYSTEM_OFF GPIO wake — hold Function 1.5 s to power on");
            return;
        }
    }

    LOG_INF("SP-1 Drum Machine: Idle -> Entering standalone Running state");
}

static smf_state_result idle_run(void* o) {
    auto& m = smf::ctx<AppMachine>(o);
    core::reset_breadcrumbs::mark_control_phase(0x10U);
    feed(m);

    if (m.wake_hold_required) {
        const int64_t elapsed_ms = k_uptime_get() - m.wake_hold_start_ms;
        sp1_controls_snapshot_t wake_snap{};
        sp1_hal_controls_poll(&wake_snap);
        const bool hal_fn_pressed =
            (wake_snap.buttons_down & SP1_BTN_BIT(SP1_BTN_FN)) != 0U;

        if (m.power != nullptr) {
            m.power->refresh_usb_power_state();
            if (m.power->is_external_power_present()) {
                // USB-C VBUS connected during hold: power on immediately.
                m.wake_hold_required = false;
                m.fn_was_pressed = m.power->function_button_pressed();
                m.fn_hold_start_ms = 0;
                sp1_ui_power_hold_init(&m.power_hold, m.fn_was_pressed);
                smf::set_state(m.ctx, app_states[STATE_RUNNING]);
                return SMF_EVENT_HANDLED;
            }

            const bool gpio_fn_pressed = m.power->function_button_pressed() || hal_fn_pressed;
            (void)sp1_ui_power_hold_update(&m.standby_wake_hold,
                                           gpio_fn_pressed,
                                           static_cast<uint32_t>(kPollCadenceMs),
                                           static_cast<uint32_t>(kFnHoldPowerOnMs),
                                           SP1_UI_POWER_RELEASE_DEBOUNCE_MS);
            if (elapsed_ms >= kWakeHoldGraceMs && !m.standby_wake_hold.holding) {
                abort_wake_to_system_off(m);
                return SMF_EVENT_HANDLED;
            }
        }

        render_wake_hold_progress(m.leds, elapsed_ms);

        if (elapsed_ms >= kFnHoldPowerOnMs) {
            m.wake_hold_required = false;
            // Require a fresh 40 ms release before the 3 s shutdown timer can arm.
            m.fn_was_pressed = true;
            m.fn_hold_start_ms = 0;
            sp1_ui_power_hold_init(&m.power_hold, true);
            smf::set_state(m.ctx, app_states[STATE_RUNNING]);
            return SMF_EVENT_HANDLED;
        }

        k_sleep(K_MSEC(kPollCadenceMs));
        return SMF_EVENT_HANDLED;
    }

    // Cold boot / reset / USB-C VBUS present: enter STATE_RUNNING immediately.
    if (m.power != nullptr) {
        m.fn_was_pressed = m.power->function_button_pressed();
    }
    sp1_ui_power_hold_init(&m.power_hold, m.fn_was_pressed);
    smf::set_state(m.ctx, app_states[STATE_RUNNING]);
    return SMF_EVENT_HANDLED;
}

// ── Running: 50 Hz SAADC faders + UI mapper + DSP sync + PWM LEDs ─

static void running_entry(void* o) {
    auto& m = smf::ctx<AppMachine>(o);
    m.next_tick_ms = 0;
    sp1_hal_leds_all_off();
    const bool initial_fn_down =
        m.fn_was_pressed || (m.power != nullptr && m.power->function_button_pressed());
    sp1_ui_power_hold_init(&m.power_hold, initial_fn_down);

    if (!m.runtime_started && m.start_runtime != nullptr) {
        m.audio_active = m.start_runtime();
        m.runtime_started = true;
        m.applied_volume = SP1_UI_VOLUME_DEFAULT;
        m.routing_initialized = false;
        m.routing_poll_ticks = 0U;
        feed(m);
    }
    /* Always schedule the boot RESETREAS + ResetBreadcrumbs report ~2 s after entering
     * STATE_RUNNING so USB-C CDC ACM has enumerated before the report is printed. */
    if (!m.boot_report_printed && m.boot_report_due_ms == 0) {
        m.boot_report_due_ms = k_uptime_get() + kBootReportDelayMs;
    }
    LOG_INF("SP-1 Drum Machine: Running (48 kHz I2S0 audio=%s + 50 Hz control loop)",
            m.audio_active ? "active" : "fallback");
}

static smf_state_result running_run(void* o) {
    auto& m = smf::ctx<AppMachine>(o);
    core::reset_breadcrumbs::mark_control_phase(0x01U);
    feed(m);

    if (!m.boot_report_printed && m.boot_report_due_ms != 0 &&
        k_uptime_get() >= m.boot_report_due_ms) {
        m.boot_report_printed = true;
        core::reset_breadcrumbs::print_boot_report();
    }

    if (check_fn_hold_shutdown(m)) {
        smf::set_state(m.ctx, app_states[STATE_SHUTTING_DOWN]);
        return SMF_EVENT_HANDLED;
    }

    core::reset_breadcrumbs::mark_control_phase(0x02U);
    if (m.midi != nullptr) {
        m.midi->poll_faders();
    }

    if (m.audio_active) {
        core::reset_breadcrumbs::mark_control_phase(0x03U);
        if (!m.routing_initialized) {
            m.routing_initialized = true;
            m.routing_poll_ticks = 0U;
            const uint8_t init_vol =
                (m.target_volume != nullptr)
                    ? static_cast<uint8_t>(__atomic_load_n(m.target_volume, __ATOMIC_ACQUIRE) & 0x7FU)
                    : SP1_UI_VOLUME_DEFAULT;
            sp1_hal_audio_set_volume(init_vol);
            m.applied_volume = init_vol;
            sp1_hal_audio_service_routing();
        } else {
            m.routing_poll_ticks++;
            if (m.routing_poll_ticks >= kRoutingPollDividerTicks) {
                m.routing_poll_ticks = 0U;
                sp1_hal_audio_service_routing();
            }
        }

        if (m.led_track_packed != nullptr && m.led_play_packed != nullptr) {
            uint32_t track_w = 0U;
            uint32_t play_w = 0U;
            uint32_t seq_stable = 0U;
            bool frame_ok = false;

            if (m.led_frame_seq != nullptr) {
                for (uint32_t attempt = 0U; attempt < 3U; ++attempt) {
                    const uint32_t seq_before = __atomic_load_n(m.led_frame_seq, __ATOMIC_ACQUIRE);
                    if ((seq_before & 1U) != 0U) {
                        if (m.led_tear_count != nullptr) {
                            (void)__atomic_fetch_add(m.led_tear_count, 1U, __ATOMIC_RELAXED);
                        }
                        continue;
                    }
                    track_w = __atomic_load_n(m.led_track_packed, __ATOMIC_ACQUIRE);
                    play_w = __atomic_load_n(m.led_play_packed, __ATOMIC_ACQUIRE);
                    const uint32_t seq_after = __atomic_load_n(m.led_frame_seq, __ATOMIC_ACQUIRE);
                    if (seq_before == seq_after) {
                        seq_stable = seq_before;
                        frame_ok = true;
                        break;
                    }
                    if (m.led_tear_count != nullptr) {
                        (void)__atomic_fetch_add(m.led_tear_count, 1U, __ATOMIC_RELAXED);
                    }
                }
                if (frame_ok) {
                    const uint32_t frame_id = seq_stable >> 1U;
                    const uint32_t delta = frame_id - m.last_led_frame_seq;
                    if (m.last_led_frame_seq != 0U) {
                        if (delta == 0U && m.led_dup_count != nullptr) {
                            (void)__atomic_fetch_add(m.led_dup_count, 1U, __ATOMIC_RELAXED);
                        } else if (delta > 1U && m.led_skip_count != nullptr) {
                            (void)__atomic_fetch_add(m.led_skip_count, delta - 1U, __ATOMIC_RELAXED);
                        }
                    }
                    m.last_led_frame_seq = frame_id;
                }
            } else {
                track_w = __atomic_load_n(m.led_track_packed, __ATOMIC_ACQUIRE);
                play_w = __atomic_load_n(m.led_play_packed, __ATOMIC_ACQUIRE);
                frame_ok = true;
            }

            if (frame_ok) {
                const sp1_led_frame_t led_frame = {
                    {
                        static_cast<uint8_t>(track_w & 0xFFU),
                        static_cast<uint8_t>((track_w >> 8U) & 0xFFU),
                        static_cast<uint8_t>((track_w >> 16U) & 0xFFU),
                        static_cast<uint8_t>((track_w >> 24U) & 0xFFU),
                    },
                    {
                        static_cast<uint8_t>(play_w & 0xFFU),
                        static_cast<uint8_t>((play_w >> 8U) & 0xFFU),
                        static_cast<uint8_t>((play_w >> 16U) & 0xFFU),
                        static_cast<uint8_t>((play_w >> 24U) & 0xFFU),
                    },
                };
                sp1_hal_leds_set_frame(&led_frame);
            }
        }

        if (m.target_volume != nullptr) {
            const uint8_t target_vol =
                static_cast<uint8_t>(__atomic_load_n(m.target_volume, __ATOMIC_ACQUIRE) & 0x7FU);
            if (target_vol != m.applied_volume) {
                sp1_hal_audio_set_volume(target_vol);
                m.applied_volume = target_vol;
            }
        }
    } else if (m.seq != nullptr && m.ui != nullptr) {
        /* Fallback 50 Hz visual/control tick when I2S/codec init failed:
         * keeps all 8 PWM LEDs, Euclidean step playback, buttons, faders,
         * and USB-MIDI live with exclusive single-thread ownership of seq/ui. */
        constexpr uint32_t kFallbackBlockFrames =
            (SP1_AUDIO_SAMPLE_RATE_HZ * static_cast<uint32_t>(kPollCadenceMs)) / 1000U;
        sp1_controls_snapshot_t snap{};
        sp1_hal_controls_poll(&snap);
        sp1_ui_mapper_update(m.ui, m.seq, &snap);

        const uint8_t target_vol = sp1_ui_mapper_get_master_volume(m.ui);
        if (target_vol != m.applied_volume) {
            sp1_hal_audio_set_volume(target_vol);
            m.applied_volume = target_vol;
        }

        sp1_seq_trigger_event_t triggers[SP1_SEQ_MAX_BLOCK_TRIGGERS];
        const uint32_t trig_count = sp1_seq_process_block(m.seq,
                                                          m.fallback_frame_counter,
                                                          kFallbackBlockFrames,
                                                          triggers,
                                                          SP1_SEQ_MAX_BLOCK_TRIGGERS);
        sp1_ui_mapper_on_triggers(m.ui, triggers, trig_count);
        m.fallback_frame_counter += static_cast<uint64_t>(kFallbackBlockFrames);

        sp1_led_frame_t led_frame{};
        sp1_ui_mapper_render_leds(
            m.ui, m.seq, static_cast<uint32_t>(kPollCadenceMs), &led_frame);
        sp1_hal_leds_set_frame(&led_frame);
    }

    if (m.seq != nullptr) {
        const bool seq_running = sp1_seq_is_running(m.seq);
        if (seq_running != m.prev_seq_running) {
            m.prev_seq_running = seq_running;
            LOG_INF("Sequencer: %s", seq_running ? "PLAYING" : "STOPPED");
        }
    }

    core::reset_breadcrumbs::mark_control_phase(0x04U);
    if (m.power != nullptr) {
        m.power->service_tick();
        const float batt = m.power->get_battery_level();
        const float clamped_batt = (batt < 0.0f) ? 0.0f : ((batt > 1.0f) ? 1.0f : batt);
        const uint32_t batt_u8 = static_cast<uint32_t>(clamped_batt * 255.0f + 0.5f);
        const uint32_t charging_bit = m.power->is_charging() ? (1U << 8U) : 0U;
        const uint32_t usb_bit = m.power->is_external_power_present() ? (1U << 9U) : 0U;
        if (m.power_status_packed != nullptr) {
            __atomic_store_n(
                m.power_status_packed, batt_u8 | charging_bit | usb_bit, __ATOMIC_RELEASE);
        }
        if (!m.audio_active && m.ui != nullptr) {
            sp1_ui_mapper_set_power_state(m.ui,
                                          clamped_batt,
                                          m.power->is_charging(),
                                          m.power->is_external_power_present());
        }
    }
    sp1_audio_cycle_stats_t cyc_stats{};
    sp1_hal_audio_get_cycle_stats(&cyc_stats);
    core::reset_breadcrumbs::mark_control_phase(0x05U);
    sp1_hal_service_background();

    core::reset_breadcrumbs::mark_control_phase(0x06U);
    static int64_t s_last_heartbeat_ms = 0;
    const int64_t now_hb_ms = k_uptime_get();
    if (s_last_heartbeat_ms == 0 || (now_hb_ms - s_last_heartbeat_ms) >= kHeartbeatIntervalMs) {
        s_last_heartbeat_ms = now_hb_ms;
        size_t main_free = 0U;
        size_t workq_free = 0U;
        (void)k_thread_stack_space_get(k_current_get(), &main_free);
        (void)k_thread_stack_space_get(&k_sys_work_q.thread, &workq_free);
        const size_t audio_free = sp1_hal_audio_get_thread_free_stack();
        const uint32_t avg_cyc = sp1_audio_cycle_stats_avg(&cyc_stats);
        uint32_t slab_to = 0U, i2s_eio = 0U, i2s_oth = 0U, over100 = 0U;
        uint32_t win_max = 0U, max_gap_us = 0U, saadc_max_us = 0U, saadc_to = 0U, saadc_n = 0U;
        sp1_hal_zephyr_get_diag(&slab_to, &i2s_eio, &i2s_oth, &over100, &win_max,
                                &max_gap_us, &saadc_max_us, &saadc_to, &saadc_n, true);
        const uint32_t led_t = (m.led_tear_count != nullptr)
            ? __atomic_load_n(m.led_tear_count, __ATOMIC_RELAXED) : 0U;
        const uint32_t led_s = (m.led_skip_count != nullptr)
            ? __atomic_load_n(m.led_skip_count, __ATOMIC_RELAXED) : 0U;
        const uint32_t led_d = (m.led_dup_count != nullptr)
            ? __atomic_load_n(m.led_dup_count, __ATOMIC_RELAXED) : 0U;
        LOG_INF("Heartbeat: up=%lld s seq=%s underruns=%u(eio=%u slab=%u ov100=%u) cyc(last=%u avg=%u wmax=%u max=%u) gap=%uus saadc=%uus led(t=%u s=%u d=%u) stack(m=%u a=%u w=%u)",
                static_cast<long long>(now_hb_ms / 1000),
                (m.seq != nullptr && sp1_seq_is_running(m.seq)) ? "PLAY" : "STOP",
                static_cast<unsigned int>(cyc_stats.underrun_count),
                static_cast<unsigned int>(i2s_eio),
                static_cast<unsigned int>(slab_to),
                static_cast<unsigned int>(over100),
                static_cast<unsigned int>(cyc_stats.last_cycles),
                static_cast<unsigned int>(avg_cyc),
                static_cast<unsigned int>(win_max),
                static_cast<unsigned int>(cyc_stats.max_cycles),
                static_cast<unsigned int>(max_gap_us),
                static_cast<unsigned int>(saadc_max_us),
                static_cast<unsigned int>(led_t),
                static_cast<unsigned int>(led_s),
                static_cast<unsigned int>(led_d),
                static_cast<unsigned int>(main_free),
                static_cast<unsigned int>(audio_free),
                static_cast<unsigned int>(workq_free));
    }

    core::reset_breadcrumbs::mark_control_phase(0x07U);
    const int64_t now_ms = k_uptime_get();
    if (m.next_tick_ms == 0 ||
        (now_ms - m.next_tick_ms) > (kPollCadenceMs * 2) ||
        (m.next_tick_ms - now_ms) > kPollCadenceMs) {
        m.next_tick_ms = now_ms + kPollCadenceMs;
    } else {
        m.next_tick_ms += kPollCadenceMs;
    }
    int64_t sleep_ms = m.next_tick_ms - now_ms;
    if (sleep_ms > kPollCadenceMs) {
        sleep_ms = kPollCadenceMs;
    }
    if (sleep_ms < 1) {
        sleep_ms = 1;
    }
    k_sleep(K_MSEC(static_cast<int32_t>(sleep_ms)));
    return SMF_EVENT_HANDLED;
}

// ── ShuttingDown: stop sequencer & audio cleanly, fade LEDs, then deep sleep ─

static void shutting_down_entry(void* o) {
    auto& m = smf::ctx<AppMachine>(o);
    LOG_INF("SP-1 Drum Machine: Shutting down");

    if (m.seq != nullptr) {
        sp1_seq_stop(m.seq);
        m.prev_seq_running = false;
    }
    sp1_hal_audio_set_mute(true);
    (void)sp1_hal_audio_stop();

    if (m.leds != nullptr) {
        m.leds->start_shutdown_fade();
    }
}

static smf_state_result shutting_down_run(void* o) {
    auto& m = smf::ctx<AppMachine>(o);
    feed(m);

    if (m.leds != nullptr) {
        m.leds->tick_fade();
        if (!m.leds->shutdown_fade_complete()) {
            k_sleep(K_MSEC(kPollCadenceMs));
            return SMF_EVENT_HANDLED;
        }
    }

    smf::set_state(m.ctx, app_states[STATE_DEEP_SLEEP]);
    return SMF_EVENT_HANDLED;
}

// ── DeepSleep: wait for fn release → sys_poweroff (battery) or soft-off standby (USB-C) ─

static void deep_sleep_entry(void* o) {
    auto& m = smf::ctx<AppMachine>(o);
    LOG_INF("SP-1 Drum Machine: DeepSleep — muting codecs and blanking LEDs");

    if (m.seq != nullptr) {
        sp1_seq_stop(m.seq);
        m.prev_seq_running = false;
    }
    sp1_hal_audio_set_mute(true);
    (void)sp1_hal_audio_stop();
    if (m.leds != nullptr) {
        m.leds->all_off();
    }
    sp1_hal_leds_all_off();

    m.fn_released_ms = 0;
    m.soft_off_standby = false;
    sp1_ui_power_hold_init(&m.standby_wake_hold, true);
}

static smf_state_result deep_sleep_run(void* o) {
    auto& m = smf::ctx<AppMachine>(o);
    feed(m);

    /* Phase 1: Wait for the user to release Function (P0.27) for >= 40 ms so the
     * power-off hold itself cannot immediately re-trigger a wake edge. */
    if (!m.soft_off_standby) {
        if (m.power != nullptr && m.power->function_button_pressed()) {
            m.fn_released_ms = 0;
            k_sleep(K_MSEC(10));
            return SMF_EVENT_HANDLED;
        }

        const int64_t now = k_uptime_get();
        if (m.fn_released_ms == 0) {
            m.fn_released_ms = now;
            k_sleep(K_MSEC(10));
            return SMF_EVENT_HANDLED;
        }

        if (now - m.fn_released_ms < kFnReleaseStableMs) {
            k_sleep(K_MSEC(10));
            return SMF_EVENT_HANDLED;
        }

        if (m.power != nullptr) {
            m.power->refresh_usb_power_state();
        }
        const bool vbus_present =
            (m.power != nullptr) && m.power->is_external_power_present();

        if (!vbus_present) {
            LOG_INF("SP-1 Drum Machine: Battery power — entering hardware SYSTEM_OFF");
            if (m.leds != nullptr) {
                m.leds->all_off();
            }
            sp1_hal_shutdown();
            if (m.power != nullptr) {
                m.power->prepare_for_system_off();
            }
            sys_poweroff();
            LOG_ERR("sys_poweroff() returned");
            k_sleep(K_FOREVER);
            return SMF_EVENT_HANDLED;
        }

        /* USB-C VBUS is present: nRF52840 cannot enter hardware SYSTEM_OFF cleanly
         * while VBUS is high, so remain in a silent soft-off standby state (all LEDs off,
         * codecs muted, sequencer stopped) waiting for a new 1.5 s Function hold. */
        m.soft_off_standby = true;
        sp1_ui_power_hold_init(&m.standby_wake_hold, false);
        LOG_INF("SP-1 Drum Machine: USB-C VBUS present — entered soft-off standby (hold Function 1.5 s to power on)");
    }

    /* Phase 2: USB-C Soft-Off Standby loop */
    if (m.power != nullptr) {
        m.power->service_tick();
        if (!m.power->is_external_power_present()) {
            LOG_INF("SP-1 Drum Machine: USB-C unplugged in standby — entering hardware SYSTEM_OFF");
            if (m.leds != nullptr) {
                m.leds->all_off();
            }
            sp1_hal_shutdown();
            m.power->prepare_for_system_off();
            sys_poweroff();
            LOG_ERR("sys_poweroff() returned");
            k_sleep(K_FOREVER);
            return SMF_EVENT_HANDLED;
        }
    }

    const bool fn_pressed = (m.power != nullptr) && m.power->function_button_pressed();
    const bool wake_ready = sp1_ui_power_hold_update(&m.standby_wake_hold,
                                                     fn_pressed,
                                                     static_cast<uint32_t>(kPollCadenceMs),
                                                     static_cast<uint32_t>(kFnHoldPowerOnMs),
                                                     SP1_UI_POWER_RELEASE_DEBOUNCE_MS);

    if (wake_ready) {
        LOG_INF("SP-1 Drum Machine: Function held 1.5 s — waking from soft-off standby");
        (void)sp1_hal_controls_init();
        if (m.ui != nullptr) {
            m.ui->initialized = false;
        }
        sp1_hal_audio_set_mute(false);
        m.soft_off_standby = false;
        m.runtime_started = false;
        m.routing_initialized = false;
        if (core::reset_breadcrumbs::has_boot_report()) {
            m.boot_report_printed = false;
            m.boot_report_due_ms = k_uptime_get() + 500;
        }
        m.fn_was_pressed = true;
        m.fn_hold_start_ms = 0;
        sp1_ui_power_hold_init(&m.power_hold, true);
        smf::set_state(m.ctx, app_states[STATE_RUNNING]);
        return SMF_EVENT_HANDLED;
    }

    if (m.standby_wake_hold.holding) {
        render_wake_hold_progress(
            m.leds, static_cast<int64_t>(m.standby_wake_hold.hold_elapsed_ms));
    } else {
        if (m.leds != nullptr) {
            m.leds->all_off();
        }
        sp1_hal_leds_all_off();
    }

    k_sleep(K_MSEC(kPollCadenceMs));
    return SMF_EVENT_HANDLED;
}

// ── State table ─────────────────────────────────────────────────

const smf_state app_states[STATE_COUNT] = {
    [STATE_IDLE] = smf::state(idle_entry, idle_run, nullptr),
    [STATE_RUNNING] = smf::state(running_entry, running_run, nullptr),
    [STATE_SHUTTING_DOWN] = smf::state(shutting_down_entry, shutting_down_run, nullptr),
    [STATE_DEEP_SLEEP] = smf::state(deep_sleep_entry, deep_sleep_run, nullptr),
};

void run(AppMachine& m) {
    smf::set_initial(m.ctx, app_states[STATE_IDLE]);
    while (smf::run(m.ctx) == 0) {
    }
    LOG_ERR("App HSM terminated unexpectedly");
}

}  // namespace app
