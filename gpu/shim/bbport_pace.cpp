// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: a steady 24 FPS while a hot phone cannot hold 30 (bbport_pace.h).
#include "bbport_pace.h"

#include "bbport_pace_rule.h"
#include "core/emulator_settings.h"

#include <fcntl.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <thread>

namespace BbPace {
namespace {
std::atomic<unsigned> low_limit{0}; ///< the lower limit while it holds, else 0
std::atomic<std::uint64_t> frames{0}, last_frame_ns{0};

std::uint64_t NowNs() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return std::uint64_t(ts.tv_sec) * 1000000000ull + std::uint64_t(ts.tv_nsec);
}

/// The first number in the file, -1 when it cannot be read.
int ReadNumber(const char* path) {
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return -1;
    }
    char text[32];
    const ssize_t n = read(fd, text, sizeof(text) - 1);
    close(fd);
    if (n <= 0) {
        return -1;
    }
    text[n] = 0;
    char* end = nullptr;
    const long value = std::strtol(text, &end, 10);
    return end == text ? -1 : int(value);
}

void Watch() {
#ifdef __linux__
    pthread_setname_np(pthread_self(), "bb:Pace");
#endif
    constexpr const char* Busy = "/sys/class/kgsl/kgsl-3d0/gpu_busy_percentage";
    if (ReadNumber(Busy) < 0) {
        std::printf("Heat pace: off (this phone does not show an app its GPU's load)\n");
        return;
    }
    std::printf("Heat pace: on (24 FPS while the GPU cannot keep 30; BB_HEAT_PACE=0: off)\n");
    std::fflush(stdout);
    Rule rule;
    unsigned limit = Rule::High;
    std::uint64_t count = frames.load(), at = last_frame_ns.load();
    while (true) {
        std::this_thread::sleep_for(std::chrono::seconds(2));
        const std::uint64_t now_count = frames.load(), now_at = last_frame_ns.load();
        const double fps = now_at > at ? double(now_count - count) * 1e9 / double(now_at - at) : 0;
        count = now_count, at = now_at;
        const unsigned next = rule.Step(fps, ReadNumber(Busy));
        if (next == limit) {
            continue;
        }
        limit = next;
        low_limit.store(next == Rule::Low ? next : 0, std::memory_order_relaxed);
        // MainActivity takes the number for the display mode.
        std::printf("Pace: %u FPS (%.1f FPS with the GPU %.0f%% busy over the last 20 s)\n", next, rule.SeenFps(),
                    rule.SeenBusy());
        std::fflush(stdout);
    }
}
} // namespace

unsigned Limit() {
    const unsigned low = low_limit.load(std::memory_order_relaxed);
    return low ? low : EmulatorSettings.GetFrameLimit();
}

void FrameSubmitted() {
    static const bool wanted = [] {
        const char* env = std::getenv("BB_HEAT_PACE");
        if ((env && env[0] == '0') || EmulatorSettings.GetFrameLimit() != Rule::High) {
            return false;
        }
        std::thread(Watch).detach();
        return true;
    }();
    if (wanted) {
        last_frame_ns.store(NowNs(), std::memory_order_relaxed);
        frames.fetch_add(1, std::memory_order_relaxed);
    }
}
} // namespace BbPace
