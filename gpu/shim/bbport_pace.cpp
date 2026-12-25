// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: 60 frames a second on the screen of a hot phone (bbport_pace.h).
#include "bbport_pace.h"

#include "bbport_frame_rate.h"
#include "bbport_pace_rule.h"
#include "core/emulator_settings.h"

#include <fcntl.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <thread>

namespace BbPace {
namespace {
std::atomic<bool> low{false}, paused{false}, failed{false};
std::atomic<unsigned> asked_for{0}, running{0};
std::atomic<std::uint64_t> frames{0}, last_frame_ns{0};
std::atomic<int> thermal_status{0};
std::atomic<float> thermal_headroom{NAN};
std::atomic<std::uint64_t> headroom_ns{0};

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

bool Generating() {
    return asked_for.load(std::memory_order_relaxed) >= 2 && !failed.load(std::memory_order_relaxed);
}

void Watch() {
#ifdef __linux__
    pthread_setname_np(pthread_self(), "bb:Pace");
#endif
    std::printf("Heat pace: on (20 FPS x3 instead of 30 x2 while the phone is hot; BB_HEAT_MODE=0: off)\n");
    std::fflush(stdout);
    Rule rule;
    std::uint64_t count = frames.load(), at = last_frame_ns.load();
    while (true) {
        std::this_thread::sleep_for(std::chrono::seconds(2));
        const std::uint64_t now_count = frames.load(), now_at = last_frame_ns.load(), now = NowNs();
        const double fps = now_at > at ? double(now_count - count) * 1e9 / double(now_at - at) : 0;
        count = now_count, at = now_at;
        if (!Generating()) {
            // Nothing makes the frames in between: the game keeps its limit, and the rule starts afresh.
            if (rule.Low()) {
                std::printf("Pace: %u FPS x1 (frame generation is off)\n", Rule::Limit);
                std::fflush(stdout);
            }
            low.store(false, std::memory_order_relaxed);
            rule = {};
            continue;
        }
        // A reading of the headroom holds for half a minute (Android refuses some of the questions).
        const bool fresh = now - headroom_ns.load() < 30'000'000'000ull;
        const Rule::Look look{.fps = fps,
                              .busy = ReadNumber("/sys/class/kgsl/kgsl-3d0/gpu_busy_percentage"),
                              .headroom = fresh ? double(thermal_headroom.load()) : NAN,
                              .status = thermal_status.load()};
        const bool before = rule.Low(), after = rule.Step(look);
        if (before == after) {
            continue;
        }
        low.store(after, std::memory_order_relaxed);
        // MainActivity takes the numbers for the display mode.
        std::printf("Pace: %u FPS x%u (headroom %.2f, thermal status %d; %.1f FPS with the GPU %d%% busy)\n",
                    after ? Rule::LowLimit : Rule::Limit, after ? Rule::LowMultiplier : asked_for.load(), look.headroom,
                    look.status, look.fps, look.busy);
        std::fflush(stdout);
    }
}

bool Wanted() {
    static const bool wanted = [] {
        const char *env = std::getenv("BB_HEAT_MODE"), *floor = std::getenv("BB_FRAME_DT_MAX_FPS");
        // Only where 20 frames a second still are the game's full speed (bbport_frame_rate.h).
        const bool full_speed = BbFrameRate::Unlocked() && floor && std::atoi(floor) <= int(Rule::LowLimit);
        return !(env && env[0] == '0') && full_speed && EmulatorSettings.GetFrameLimit() == Rule::Limit;
    }();
    return wanted;
}
} // namespace

bool Low() {
    return low.load(std::memory_order_relaxed) && Generating() && !paused.load(std::memory_order_relaxed) &&
           running.load(std::memory_order_relaxed) == Rule::LowMultiplier;
}

unsigned Limit() {
    return Low() ? Rule::LowLimit : EmulatorSettings.GetFrameLimit();
}

unsigned Multiplier(unsigned asked) {
    asked_for.store(asked, std::memory_order_relaxed);
    return low.load(std::memory_order_relaxed) && Generating() ? Rule::LowMultiplier : asked;
}

void Running(unsigned multiplier) {
    running.store(multiplier, std::memory_order_relaxed);
}

void PauseGeneration(bool now) {
    paused.store(now, std::memory_order_relaxed);
}

void GenerationFailed() {
    failed.store(true, std::memory_order_relaxed);
}

void FrameSubmitted() {
    if (!Wanted()) {
        return;
    }
    static const bool started = [] {
        std::thread(Watch).detach();
        return true;
    }();
    static_cast<void>(started);
    last_frame_ns.store(NowNs(), std::memory_order_relaxed);
    frames.fetch_add(1, std::memory_order_relaxed);
}

void NoteThermal(int status, float headroom) {
    thermal_status.store(status, std::memory_order_relaxed);
    if (std::isfinite(headroom)) {
        thermal_headroom.store(headroom, std::memory_order_relaxed);
        headroom_ns.store(NowNs(), std::memory_order_relaxed);
    }
}
} // namespace BbPace
