// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: fewer frames of the game's own on a hot phone (bbport_pace.h).
#include "bbport_pace.h"

#include "bbport_frame_rate.h"
#include "bbport_pace_rule.h"
#include "bbport_steady.h"
#include "core/emulator_settings.h"

#include <pthread.h>
#include <time.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <thread>

namespace BbPace {
namespace {
std::atomic<bool> generating{false};
std::atomic<float> now_limit{0}; ///< 0: the player's
std::atomic<std::uint64_t> frames{0}, last_frame_ns{0};
std::atomic<int> thermal_status{0};
std::atomic<float> thermal_headroom{NAN};
std::atomic<std::uint64_t> headroom_ns{0};

std::uint64_t NowNs() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return std::uint64_t(ts.tv_sec) * 1000000000ull + std::uint64_t(ts.tv_nsec);
}

/// Whether the game may make fewer frames than its limit: only where 20 a second still are its full speed (bbport_frame_rate.h).
bool FullSpeedAt20() {
    static const bool yes = [] {
        const char* floor = std::getenv("BB_FRAME_DT_MAX_FPS");
        return BbFrameRate::Unlocked() && floor && std::atoi(floor) <= int(Rule::Least) &&
               EmulatorSettings.GetFrameLimit() == unsigned(Rule::Usual);
    }();
    return yes;
}

bool Wanted() {
    static const bool wanted = [] {
        const char* env = std::getenv("BB_HEAT_MODE");
        return !(env && env[0] == '0') && FullSpeedAt20();
    }();
    return wanted;
}

void Watch() {
#ifdef __linux__
    pthread_setname_np(pthread_self(), "bb:Pace");
#endif
    const bool heat = Wanted();
    std::printf("Heat pace: %s\n", heat ? "on (the game's limit goes from 30 FPS down to 20 while the phone is hot, frame generation fills the rest; "
                                         "BB_HEAT_MODE=0: off)"
                                       : "off");
    std::fflush(stdout);
    Rule rule;
    std::uint64_t count = frames.load(), at = last_frame_ns.load(), told_ns = 0;
    double told = Rule::Usual;
    while (true) {
        for (int i = 0; i < 8; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            BbSteady::Tick();
        }
        BbSteady::Report();
        if (!heat) {
            continue;
        }
        const std::uint64_t now_count = frames.load(), now_at = last_frame_ns.load(), now = NowNs();
        const double fps = now_at > at ? double(now_count - count) * 1e9 / double(now_at - at) : 0;
        count = now_count, at = now_at;
        if (!generating.load(std::memory_order_relaxed)) {
            // Nothing makes the frames in between: the game keeps its limit, and the rule starts afresh.
            now_limit.store(0, std::memory_order_relaxed);
            rule = {};
            continue;
        }
        // A reading of the headroom holds for half a minute (Android refuses some of the questions).
        const bool fresh = now - headroom_ns.load() < 30'000'000'000ull;
        const Rule::Look look{.fps = fps,
                              .headroom = fresh ? double(thermal_headroom.load()) : NAN,
                              .status = thermal_status.load()};
        const double limit = rule.Step(look);
        now_limit.store(limit < Rule::Usual ? float(limit) : 0.0f, std::memory_order_relaxed);
        if (std::abs(limit - told) >= 1 && now - told_ns > 20'000'000'000ull) {
            told = limit, told_ns = now;
            std::printf("Heat pace: %.1f FPS of the game's own (headroom %.2f, thermal status %d)\n", limit, look.headroom, look.status);
            std::fflush(stdout);
        }
    }
}
} // namespace

double Limit() {
    const double usual = EmulatorSettings.GetFrameLimit();
    const float hot = now_limit.load(std::memory_order_relaxed);
    return hot > 0 && generating.load(std::memory_order_relaxed) ? double(hot) : usual;
}

bool LongSteps() {
    return generating.load(std::memory_order_relaxed) && FullSpeedAt20();
}

void Generating(bool on) {
    generating.store(on, std::memory_order_relaxed);
}

void FrameSubmitted() {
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
