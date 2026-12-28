// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: a new frame on the screen at every refresh (bbport_steady.h).
#include "bbport_steady.h"

#include "bbport_steady_rule.h"
#include "bbport_toggles.h"
#include "core/emulator_settings.h"
#include "video_core/renderer_vulkan/vk_gpu_time.h"

#include <fcntl.h>
#include <linux/sync_file.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <vector>

#ifndef BB_KGSL_DIR // a test has its own
#define BB_KGSL_DIR "/sys/class/kgsl/kgsl-3d0/"
#endif

namespace Vulkan {
extern std::atomic<std::uint64_t> g_bb_compile_ns; // vk_pipeline_cache.cpp
} // namespace Vulkan

namespace BbSteady {
/// When the sync file was signalled, CLOCK_MONOTONIC in ns; 0: not yet; -1: the kernel does not say. (A test has its own.)
std::int64_t FenceTime(int fd);

namespace {
double NowMs() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return double(ts.tv_sec) * 1e3 + double(ts.tv_nsec) / 1e6;
}

/// The first number in the file, 0 when it cannot be read.
double ReadNumber(const char* path) {
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return 0;
    }
    char text[32];
    const ssize_t n = read(fd, text, sizeof(text) - 1);
    close(fd);
    if (n <= 0) {
        return 0;
    }
    text[n] = 0;
    return std::strtod(text, nullptr);
}

/// What a frame of the game needs of the GPU besides its own drawing and frame generation: the copies to the app's buffers.
constexpr double OtherMs = 0.9;
/// The share of the GPU's time the game may plan with, and the least frames a second it is held to by it.
constexpr double Room = 0.98, LeastByGpu = 20;

// ---- The present thread's ----
struct Cycle {
    double started; ///< Next
    int fence;      ///< its first frame's
};
struct Work {
    int began, done;
};
struct Present {
    Rule rule;
    double started = 0;
    std::deque<Cycle> cycles; ///< handed over, not known to be complete
    std::deque<Work> works;
    double generation_ms = 0;
    int unknown = 0;    ///< fences in a row the kernel said nothing of
    bool blind = false; ///< it never does
    std::array<double, 256> latches{};
    std::uint64_t latch_count = 0;
    std::uint64_t compile_ns = 0, waited_ns = 0, idle_ns = 0, uploads = 0; ///< at the last frame (long frames)
} present;

// ---- Between the threads ----
std::atomic<bool> following{false};
std::atomic<float> correction{0};    ///< ms, to the limit's frame time
std::atomic<float> gpu_needs{0};     ///< ms the GPU needs for a frame of the game, at the clock the phone allows; 0: not known
std::atomic<float> clock_share{0};   ///< the GPU's clock as a share of that one; 0: not known
std::atomic<float> clock_mhz{0}, clock_most{0};
std::atomic<float> frame_time{0};    ///< ms, FrameTime's last answer
std::atomic<float> asked_limit{0};

// ---- For the log ----
enum LongFrame { LongShaders, LongUploads, LongGpu, LongGame, LongOther, LongCount };
struct Stats {
    double since = 0;
    std::vector<float> times;          ///< of the game's frames, ms
    unsigned more[3]{};                ///< cycles with this many frames more than usual
    unsigned planned = 0, spaced = 0;  ///< cycles that followed the display, and the others
    std::uint64_t shown = 0, waits = 0;
    double reserve = 0, least_reserve = 1e9, buffer_ms = 0;
    unsigned longs[LongCount]{};
    double margin = 0, delay = 0, generation = 0, refresh = 0; ///< as they were last
};
std::mutex stats_mutex;
Stats stats;
std::uint64_t waits_told = 0;

/// Takes in what the GPU has finished since.
void Learn(Present& p) {
    while (!p.cycles.empty()) {
        const Cycle c = p.cycles.front();
        const std::int64_t at = FenceTime(c.fence);
        if (at == 0 && p.cycles.size() < 8) {
            break;
        }
        p.unknown = at < 0 ? p.unknown + 1 : 0;
        if (p.unknown >= 20 && !p.blind) {
            p.blind = true;
            std::printf("Steady pace: off (this phone's kernel does not say when the GPU was done with a frame)\n");
            std::fflush(stdout);
        }
        if (at > 0) {
            p.rule.Ready(c.started, double(at) / 1e6);
        }
        close(c.fence);
        p.cycles.pop_front();
    }
    while (!p.works.empty()) {
        const Work w = p.works.front();
        const std::int64_t done = FenceTime(w.done), began = FenceTime(w.began);
        if ((done == 0 || began == 0) && p.works.size() < 8) {
            break;
        }
        if (done > 0 && began > 0 && done > began) {
            const double ms = double(done - began) / 1e6;
            if (ms < 100) {
                p.generation_ms += (ms - p.generation_ms) * (p.generation_ms > 0 ? 0.1 : 1);
            }
        }
        close(w.began);
        close(w.done);
        p.works.pop_front();
    }
}

/// What a frame of the game that took much longer than it should was waiting for.
void NoteLongFrame(Present& p, double took) {
    using namespace BbStats;
    const std::uint64_t compile = Vulkan::g_bb_compile_ns.load(std::memory_order_relaxed), waited = present_wait_ns.load(std::memory_order_relaxed),
                        idle = gpu_idle_ns.load(std::memory_order_relaxed),
                        uploads = image_upload_bytes.load(std::memory_order_relaxed) + buffer_upload_bytes.load(std::memory_order_relaxed);
    const double should = std::max<double>(frame_time.load(std::memory_order_relaxed), 20);
    if (took > 1.35 * should && took < 1000) {
        const double late = took - should;
        const LongFrame why = double(compile - p.compile_ns) / 1e6 > 0.4 * late ? LongShaders
                              : uploads - p.uploads > (12u << 20)               ? LongUploads
                              : double(waited - p.waited_ns) / 1e6 > 0.6 * late ? LongGpu
                              : double(idle - p.idle_ns) / 1e6 > 0.6 * took     ? LongGame
                                                                                : LongOther;
        std::scoped_lock lock{stats_mutex};
        ++stats.longs[why];
    }
    p.compile_ns = compile, p.waited_ns = waited, p.idle_ns = idle, p.uploads = uploads;
}
} // namespace

#ifndef BB_STEADY_TEST
std::int64_t FenceTime(int fd) {
    std::array<sync_fence_info, 8> fences{};
    sync_file_info info{};
    info.num_fences = fences.size();
    info.sync_fence_info = reinterpret_cast<std::uintptr_t>(fences.data());
    if (ioctl(fd, SYNC_IOC_FILE_INFO, &info) != 0 || info.status < 0) {
        return -1;
    }
    if (info.status == 0) {
        return 0;
    }
    std::uint64_t at = 0;
    for (unsigned i = 0; i < std::min<unsigned>(info.num_fences, fences.size()); ++i) {
        at = std::max<std::uint64_t>(at, fences[i].timestamp_ns);
    }
    return at ? std::int64_t(at) : -1;
}
#endif

bool Wanted() {
    static const bool wanted = [] {
        const char* env = std::getenv("BB_STEADY");
        return !(env && env[0] == '0') && EmulatorSettings.GetFrameLimit() != 0;
    }();
    return wanted;
}

std::uint32_t FrameMicroseconds(unsigned multiplier) {
    return Wanted() && multiplier >= 2 ? std::uint32_t(1000000 / (EmulatorSettings.GetFrameLimit() * multiplier)) : 0;
}

unsigned Most(unsigned multiplier) {
    return Wanted() ? 4 : multiplier;
}

Plan Next(unsigned multiplier, unsigned most) {
    Present& p = present;
    const double now = NowMs();
    const double took = p.started > 0 ? now - p.started : 0;
    p.rule.Use({.refresh = 1000.0 / (double(EmulatorSettings.GetFrameLimit()) * multiplier), .usual = multiplier, .most = std::max(multiplier, most)});
    Learn(p);
    const bool follows = !p.blind && p.rule.Follows(now);
    const unsigned frames = p.rule.Next(now);
    p.started = now;
    const float usual = 1000.0f / float(EmulatorSettings.GetFrameLimit());
    correction.store(follows ? float(p.rule.Period(usual)) - usual : 0, std::memory_order_relaxed);
    const float drawing = Vulkan::GpuTime::FrameMs(), share = clock_share.load(std::memory_order_relaxed);
    gpu_needs.store(drawing > 0 && p.generation_ms > 0 ? float((drawing + p.generation_ms + OtherMs) * share) : 0,
                    std::memory_order_relaxed);
    following.store(follows, std::memory_order_relaxed);
    NoteLongFrame(p, took);
    {
        std::scoped_lock lock{stats_mutex};
        if (stats.since == 0) {
            stats.since = now;
        }
        if (took > 0 && took < 1000) {
            stats.times.push_back(float(took));
        }
        if (follows) {
            ++stats.planned;
            stats.more[std::min(frames - multiplier, 2u)] += frames > multiplier;
            stats.reserve += p.rule.Reserve();
            stats.least_reserve = std::min(stats.least_reserve, p.rule.Reserve());
        } else {
            ++stats.spaced;
        }
        stats.waits = p.rule.Waits();
        stats.margin = p.rule.Margin(), stats.delay = p.rule.Delay(), stats.refresh = p.rule.Refresh();
        stats.generation = p.generation_ms;
    }
    static bool told = false;
    if (follows && !told) {
        told = true;
        std::printf("Steady pace: on (%u frames on the screen for each of the game's, up to %u when it is late; %.2f ms each; "
                    "BB_STEADY=0: off)\n",
                    multiplier, most, p.rule.Refresh());
        std::fflush(stdout);
    }
    return {follows ? frames : multiplier, follows};
}

void Generation(int began, int done) {
    if (began >= 0 && done >= 0) {
        present.works.push_back({began, done});
        return;
    }
    for (const int fd : {began, done}) {
        if (fd >= 0) {
            close(fd);
        }
    }
}

void Handed(std::uint64_t last, int first_fence) {
    Present& p = present;
    p.rule.Handed(last);
    if (first_fence >= 0) {
        p.cycles.push_back({p.started, first_fence});
    } else {
        p.rule.Ready(p.started, NowMs());
    }
}

void Restart() {
    Present& p = present;
    for (const Cycle& c : p.cycles) {
        close(c.fence);
    }
    for (const Work& w : p.works) {
        close(w.began);
        close(w.done);
    }
    p.cycles.clear();
    p.works.clear();
    p.rule.Restart();
    p.latch_count = 0;
    p.started = 0;
    following.store(false, std::memory_order_relaxed);
}

void Shown(std::uint64_t frame, std::uint64_t ns) {
    Present& p = present;
    const double ms = double(ns) / 1e6;
    p.rule.Shown(frame, ms);
    p.latches[p.latch_count++ % p.latches.size()] = ms;
    std::scoped_lock lock{stats_mutex};
    ++stats.shown;
}

void WaitedForBuffer(std::chrono::nanoseconds time) {
    std::scoped_lock lock{stats_mutex};
    stats.buffer_ms += double(time.count()) / 1e6;
}

float ShownPerSecond() {
    const Present& p = present;
    const std::uint64_t kept = std::min<std::uint64_t>(p.latch_count, p.latches.size());
    if (kept < 10) {
        return 0;
    }
    const auto at = [&](std::uint64_t back) { return p.latches[(p.latch_count - 1 - back) % p.latches.size()]; };
    const double newest = at(0);
    if (NowMs() - newest > 700) {
        return 0;
    }
    std::uint64_t back = 0;
    while (back + 1 < kept && newest - at(back + 1) < 1000.5) {
        ++back;
    }
    return newest > at(back) ? float(double(back) * 1000 / (newest - at(back))) : 0;
}

std::chrono::nanoseconds FrameTime(double limit) {
    if (limit <= 0) {
        return {};
    }
    double ms = 1000 / limit;
    if (following.load(std::memory_order_relaxed)) {
        if (const double needs = gpu_needs.load(std::memory_order_relaxed); needs > 0) {
            ms = std::max(ms, std::min(needs / Room, 1000 / LeastByGpu));
        }
        // At the player's limit each of the game's frames has the same number of refreshes, and the two clocks have to
        // go together. Below it the number varies, which keeps the reserve by itself.
        if (ms < 1000.0 / EmulatorSettings.GetFrameLimit() + 0.05) {
            ms += correction.load(std::memory_order_relaxed);
        }
    }
    frame_time.store(float(ms), std::memory_order_relaxed);
    asked_limit.store(float(limit), std::memory_order_relaxed);
    return std::chrono::nanoseconds(std::int64_t(ms * 1e6));
}

void Tick() {
    // Without the two the GPU's time is no measure of what it can do: the governor lowers the clock of a GPU that waits.
    static bool readable = true;
    if (!readable) {
        return;
    }
    const double clock = ReadNumber(BB_KGSL_DIR "clock_mhz"), most = ReadNumber(BB_KGSL_DIR "max_clock_mhz");
    if (clock <= 0 || most <= 0) {
        readable = false;
        clock_share.store(0, std::memory_order_relaxed);
        return;
    }
    const float share = float(std::min(clock / most, 1.0)), before = clock_share.load(std::memory_order_relaxed);
    clock_share.store(before > 0 ? before + (share - before) * 0.3f : share, std::memory_order_relaxed);
    const auto follow = [](std::atomic<float>& mean, double value) {
        const float old = mean.load(std::memory_order_relaxed);
        mean.store(old > 0 ? old + (float(value) - old) * 0.1f : float(value), std::memory_order_relaxed);
    };
    follow(clock_mhz, clock);
    follow(clock_most, most);
}

void Report() {
    Stats s;
    const double now = NowMs();
    {
        std::scoped_lock lock{stats_mutex};
        if (stats.since == 0 || now - stats.since < 30000) {
            return;
        }
        std::swap(s, stats);
        stats.since = now;
        stats.waits = s.waits;
    }
    if (s.times.size() < 30) {
        return;
    }
    const double seconds = (now - s.since) / 1000;
    std::sort(s.times.begin(), s.times.end());
    const auto at = [&](double q) { return s.times[std::min(s.times.size() - 1, std::size_t(q * double(s.times.size())))]; };
    char text[900];
    int n = std::snprintf(text, sizeof(text), "Frames %.0f s: %.1f new ones on the screen a second, %llu refreshes without; the game's own %.1f a second "
                          "(%.1f ms, 95%% within %.1f, longest %.0f), one more made for %u, two for %u",
                          seconds, double(s.shown) / seconds, static_cast<unsigned long long>(s.waits - waits_told),
                          double(s.times.size()) / seconds, at(0.5), at(0.95), s.times.back(), s.more[1], s.more[2]);
    waits_told = s.waits;
    const auto add = [&](const char* format, auto... values) {
        if (n > 0 && n < int(sizeof(text))) {
            n += std::snprintf(text + n, sizeof(text) - std::size_t(n), format, values...);
        }
    };
    add("; GPU %.1f ms for one of them and %.1f to generate, at %.0f of %.0f MHz", Vulkan::GpuTime::FrameMs(), s.generation,
        clock_mhz.load(), clock_most.load());
    add("; the limit %.1f a second, %.1f by the GPU", asked_limit.load(), gpu_needs.load() > 0 ? 1000 * Room / gpu_needs.load() : 0.0);
    if (s.planned) {
        add("; reserve %.1f ms (least %.1f, margin %.1f), complete after %.1f, a refresh %.3f", s.reserve / s.planned, s.least_reserve, s.margin,
            s.delay, s.refresh);
    }
    if (s.spaced) {
        add("; %u spaced by time", s.spaced);
    }
    if (s.buffer_ms >= 1) {
        add("; %.0f ms waiting for a buffer", s.buffer_ms);
    }
    static const char* const names[LongCount] = {"new shaders", "uploads", "the GPU", "the game's code", "other"};
    const char* sep = "; long frames: ";
    for (int i = 0; i < LongCount; ++i) {
        if (s.longs[i]) {
            add("%s%u %s", sep, s.longs[i], names[i]);
            sep = ", ";
        }
    }
    std::printf("%s\n", text);
    std::fflush(stdout);
}
} // namespace BbSteady
