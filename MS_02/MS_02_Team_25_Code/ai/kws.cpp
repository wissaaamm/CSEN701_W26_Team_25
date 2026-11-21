#include "kws.h"

#include <cstdio>
#include <cstring>

#include "pico/critical_section.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "pico/util/queue.h"

#include "config.h"
#include "kws_config.h"

#include "edge-impulse-sdk/classifier/ei_run_classifier.h"

static_assert(EI_CLASSIFIER_FREQUENCY == MIC_SAMPLE_RATE_HZ,
              "model sample rate must match the mic (16 kHz)");

namespace {

constexpr uint32_t WINDOW = EI_CLASSIFIER_RAW_SAMPLE_COUNT;   // 16000 = 1 s
constexpr uint32_t STRIDE = MIC_SAMPLE_RATE_HZ * KWS_STRIDE_MS / 1000;
constexpr uint32_t BLOCK  = MicMax9814::BLOCK_SAMPLES;

MicMax9814 *g_mic = nullptr;

// ring buffer: written by core 0, copied out by core 1 under the lock
int16_t            ring[WINDOW];
uint32_t           ring_pos = 0;
volatile uint32_t  samples_total = 0;
critical_section_t ring_lock;

// set by core 0 (game), read by core 1
volatile bool moving = false;

// core 1 only
int16_t  window_buf[WINDOW];
VoiceCmd last_cmd = VoiceCmd::NONE;
uint32_t last_cmd_ms = 0;
VoiceCmd streak_cmd = VoiceCmd::NONE;   // command that passed the threshold in the last windows
uint32_t streak = 0;                    // how many windows in a row

queue_t events;

// inference needs much more stack than the default 2 KB for core 1
uint32_t core1_stack[16 * 1024 / sizeof(uint32_t)];

VoiceCmd cmd_from_label(const char *label) {
    if (std::strcmp(label, "go_car") == 0)  return VoiceCmd::GO_CAR;
    if (std::strcmp(label, "forward") == 0) return VoiceCmd::FORWARD;
    if (std::strcmp(label, "left") == 0)    return VoiceCmd::LEFT;
    if (std::strcmp(label, "right") == 0)   return VoiceCmd::RIGHT;
    if (std::strcmp(label, "stop") == 0)    return VoiceCmd::STOP;
    return VoiceCmd::NONE;   // unknown, noise
}

int get_window_data(size_t offset, size_t length, float *out) {
    ei::numpy::int16_to_float(&window_buf[offset], out, length);
    return 0;
}

// copy the newest 1 s out of the ring, oldest sample first
void snapshot_window() {
    critical_section_enter_blocking(&ring_lock);
    const uint32_t tail = WINDOW - ring_pos;
    std::memcpy(window_buf, &ring[ring_pos], tail * sizeof(int16_t));
    std::memcpy(&window_buf[tail], ring, ring_pos * sizeof(int16_t));
    critical_section_exit(&ring_lock);
}

// command this window votes for, or NONE. moving: only "stop", at its own
// threshold even when "noise" scores higher (motor noise drowns the word).
VoiceCmd candidate(const ei_impulse_result_t &res, float &score_out) {
    if (moving) {
        for (size_t i = 0; i < EI_CLASSIFIER_LABEL_COUNT; ++i) {
            if (cmd_from_label(res.classification[i].label) == VoiceCmd::STOP) {
                score_out = res.classification[i].value;
                return score_out >= KWS_THRESH_STOP_MOVING ? VoiceCmd::STOP : VoiceCmd::NONE;
            }
        }
        return VoiceCmd::NONE;
    }

    size_t best = 0;
    for (size_t i = 1; i < EI_CLASSIFIER_LABEL_COUNT; ++i) {
        if (res.classification[i].value > res.classification[best].value) best = i;
    }
    const VoiceCmd cmd = cmd_from_label(res.classification[best].label);
    score_out = res.classification[best].value;
    if (cmd == VoiceCmd::NONE) return VoiceCmd::NONE;   // unknown, noise

    const float need = (cmd == VoiceCmd::STOP) ? KWS_THRESH_STOP : KWS_THRESH;
    return score_out >= need ? cmd : VoiceCmd::NONE;
}

// thresholds + consecutive windows + refractory time.
// returns NONE if nothing should be acted on.
VoiceCmd filter(const ei_impulse_result_t &res, float &score_out) {
    const VoiceCmd cmd = candidate(res, score_out);
    if (cmd == VoiceCmd::NONE) {
        streak_cmd = VoiceCmd::NONE;
        streak = 0;
        return VoiceCmd::NONE;
    }

    // a real word stays in several overlapping windows, a random syllable
    // in normal talking usually wins only one
    if (cmd == streak_cmd) {
        ++streak;
    } else {
        streak_cmd = cmd;
        streak = 1;
    }
    // "stop" must never be delayed, and "go car" is only listened for in the
    // 5 s after the button press, so neither needs the extra window
    const bool single = (cmd == VoiceCmd::STOP || cmd == VoiceCmd::GO_CAR);
    const uint32_t need = single ? 1 : KWS_CONFIRM_WINDOWS;
    if (streak < need) return VoiceCmd::NONE;

    // overlapping windows hear the same word several times, accept it once
    const uint32_t now = to_ms_since_boot(get_absolute_time());
    if (cmd == last_cmd && now - last_cmd_ms < KWS_REFRACTORY_MS) {
        last_cmd_ms = now;
        return VoiceCmd::NONE;
    }
    last_cmd = cmd;
    last_cmd_ms = now;
    return cmd;
}

void print_scores(const ei_impulse_result_t &res) {
    printf("kws");
    for (size_t i = 0; i < EI_CLASSIFIER_LABEL_COUNT; ++i) {
        printf(" %s %.2f", res.classification[i].label,
               static_cast<double>(res.classification[i].value));
    }
    printf(" | dsp %d ms, nn %d ms\n", res.timing.dsp, res.timing.classification);
}

[[noreturn]] void core1_main() {
    uint32_t done_at = 0;
    while (true) {
        // wait for a full first window, then for STRIDE new samples
        const uint32_t total = samples_total;
        if (total < WINDOW || total - done_at < STRIDE) {
            sleep_ms(2);
            continue;
        }
        done_at = total;
        snapshot_window();

        signal_t signal;
        signal.total_length = WINDOW;
        signal.get_data = &get_window_data;
        ei_impulse_result_t res = {};
        const EI_IMPULSE_ERROR err = run_classifier(&signal, &res, false);
        if (err != EI_IMPULSE_OK) {
            printf("kws: run_classifier error %d\n", static_cast<int>(err));
            continue;
        }
        if (KWS_DEBUG) print_scores(res);

        float score = 0.0f;
        const VoiceCmd cmd = filter(res, score);
        if (cmd != VoiceCmd::NONE) {
            KwsEvent ev{cmd, static_cast<uint8_t>(score * 100.0f + 0.5f),
                        to_ms_since_boot(get_absolute_time())};
            if (!queue_try_add(&events, &ev)) {
                printf("kws: queue full, dropped %s\n", voice_cmd_name(cmd));
            } else if (KWS_DEBUG) {
                printf("kws: >>> %s (%u%%)\n", voice_cmd_name(cmd), ev.score_pct);
            }
        }
    }
}

}  // namespace

const char *voice_cmd_name(VoiceCmd c) {
    switch (c) {
        case VoiceCmd::GO_CAR:  return "go_car";
        case VoiceCmd::FORWARD: return "forward";
        case VoiceCmd::LEFT:    return "left";
        case VoiceCmd::RIGHT:   return "right";
        case VoiceCmd::STOP:    return "stop";
        default:                return "none";
    }
}

bool kws_init(MicMax9814 &mic) {
    g_mic = &mic;
    critical_section_init(&ring_lock);
    queue_init(&events, sizeof(KwsEvent), 8);

    if (!mic.init()) return false;
    mic.start();

    printf("kws: %d labels, window %lu samples, stride %lu ms\n",
           EI_CLASSIFIER_LABEL_COUNT, static_cast<unsigned long>(WINDOW),
           static_cast<unsigned long>(KWS_STRIDE_MS));
    multicore_launch_core1_with_stack(core1_main, core1_stack, sizeof(core1_stack));
    return true;
}

void kws_poll() {
    static int16_t block[BLOCK];
    if (g_mic == nullptr || !g_mic->read_block(block)) return;

    critical_section_enter_blocking(&ring_lock);
    uint32_t n = 0;
    while (n < BLOCK) {
        uint32_t chunk = BLOCK - n;
        if (chunk > WINDOW - ring_pos) chunk = WINDOW - ring_pos;
        std::memcpy(&ring[ring_pos], &block[n], chunk * sizeof(int16_t));
        ring_pos = (ring_pos + chunk) % WINDOW;
        n += chunk;
    }
    samples_total = samples_total + BLOCK;
    critical_section_exit(&ring_lock);
}

void kws_set_moving(bool m) {
    moving = m;
}

bool kws_get(KwsEvent &out) {
    return queue_try_remove(&events, &out);
}

void kws_flush() {
    KwsEvent ev;
    while (queue_try_remove(&events, &ev)) {
    }
}
