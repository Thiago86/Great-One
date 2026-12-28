// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: what a frame that took too long did (bbport_hitch.h).
#include "bbport_hitch.h"

#include "bbport_pace.h"
#include "bbport_reaper.h"
#include "bbport_toggles.h"

#include <fcntl.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>

namespace Vulkan {
extern std::atomic<std::uint64_t> g_bb_compile_ns; // vk_pipeline_cache.cpp
} // namespace Vulkan

namespace BbHitch {
namespace {
using u64 = std::uint64_t;

struct Thread {
    const char* label;
    const char* name; ///< its start
    int fd = -1;      ///< /proc/self/task/<tid>/schedstat
    u64 ran = 0, waited = 0;       ///< on a core, and for one, since it started, ns
    u64 frame_ran = 0, frame_waited = 0; ///< ... in the last frame
    bool known = false;
};
std::mutex lock;
std::array<Thread, 5> threads{{{"main", ""}, {"GXRender", "GXRender"}, {"GpuComm", "shadPS4:GpuComm"}, {"DrawRec", "bb:DrawRec"}, {"VkRecorder", "bb:VkRecorder"}}};

bool On() {
    static const bool on = [] {
        const char* env = std::getenv("BB_HITCH_LOG");
        return !(env && env[0] == '0');
    }();
    return on;
}

void Open(Thread& t) {
    if (t.fd >= 0) {
        return; // the first of that name
    }
    char path[64];
    std::snprintf(path, sizeof(path), "/proc/self/task/%d/schedstat", int(gettid()));
    t.fd = open(path, O_RDONLY | O_CLOEXEC);
}

void Measure(Thread& t) {
    t.frame_ran = t.frame_waited = 0;
    if (t.fd < 0) {
        return;
    }
    char text[96];
    const ssize_t n = pread(t.fd, text, sizeof(text) - 1, 0);
    if (n <= 0) {
        close(t.fd); // the thread ended
        t.fd = -1;
        t.known = false;
        return;
    }
    text[n] = 0;
    char* end = nullptr;
    const u64 ran = std::strtoull(text, &end, 10), waited = end ? std::strtoull(end, nullptr, 10) : 0;
    if (t.known && ran >= t.ran && waited >= t.waited) {
        t.frame_ran = ran - t.ran;
        t.frame_waited = waited - t.waited;
    }
    t.ran = ran, t.waited = waited, t.known = true;
}

/// Counters that only grow (but for the idle time, which the frame statistics set back when they are on).
struct Counts {
    u64 gpu_wait, idle, uploads, images, image_bytes, shared, share_ns, put_off, returned, ranges, blocks, compile_ns, major, minor;
};
Counts Read() {
    const auto get = [](const std::atomic<u64>& c) { return c.load(std::memory_order_relaxed); };
    rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
    return {get(BbStats::present_wait_ns), get(BbStats::gpu_idle_ns), get(BbStats::buffer_upload_bytes), get(BbStats::images_registered),
            get(BbStats::image_upload_bytes), get(BbStats::granules_shared), get(BbStats::granule_share_ns), get(BbStats::granules_put_off),
            get(BbStats::vram_copies_returned), get(BbStats::bind_ranges), get(BbStats::bind_blocks), get(Vulkan::g_bb_compile_ns),
            u64(usage.ru_majflt), u64(usage.ru_minflt)};
}

u64 Since(u64 now, u64 before) {
    return now >= before ? now - before : now;
}

/// One line, put together piece by piece.
struct Line {
    char text[1000];
    int n = 0;
    template <typename... Values>
    void Add(const char* format, Values... values) {
        if (n >= 0 && n < int(sizeof(text))) {
            n += std::snprintf(text + n, sizeof(text) - std::size_t(n), format, values...);
        }
    }
};

/// What the memory did between the two, only what there was of it.
void AddMemory(Line& line, const Counts& now, const Counts& before) {
    const auto since = [&](u64 Counts::* c) { return Since(now.*c, before.*c); };
    using ull = unsigned long long;
    if (const u64 n = since(&Counts::uploads); n >= 50000) {
        line.Add("; uploads %.1f MB", double(n) / 1e6);
    }
    if (const u64 n = since(&Counts::images)) {
        line.Add("; new images %llu, %.1f MB", ull(n), double(since(&Counts::image_bytes)) / 1e6);
    }
    if (const u64 n = since(&Counts::shared)) {
        line.Add("; granules shared %llu in %.1f ms", ull(n), double(since(&Counts::share_ns)) / 1e6);
    }
    if (const u64 n = since(&Counts::put_off)) {
        line.Add("; put off %llu", ull(n));
    }
    if (const u64 n = since(&Counts::returned)) {
        line.Add("; copies returned %llu", ull(n));
    }
    if (const u64 n = since(&Counts::ranges)) {
        line.Add("; binds %llu ranges, %llu blocks", ull(n), ull(since(&Counts::blocks)));
    }
    if (const u64 n = since(&Counts::compile_ns); n >= 100000) {
        line.Add("; shaders %.1f ms", double(n) / 1e6);
    }
    line.Add("; page faults %llu from storage, %llu others", ull(since(&Counts::major)), ull(since(&Counts::minor)));
}
} // namespace

void MainThread() {
    if (On()) {
        std::scoped_lock lk{lock};
        Open(threads[0]);
    }
}

void ThreadNamed(const char* name) {
    if (!name || !On()) {
        return;
    }
    for (std::size_t i = 1; i < threads.size(); ++i) {
        if (!std::strncmp(name, threads[i].name, std::strlen(threads[i].name))) {
            std::scoped_lock lk{lock};
            Open(threads[i]);
            return;
        }
    }
}

void FrameSubmitted() {
    if (!On()) {
        return;
    }
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    const u64 now = u64(ts.tv_sec) * 1000000000ull + u64(ts.tv_nsec);
    std::scoped_lock lk{lock};
    static u64 last = 0, minute = 0, second = 0;
    static unsigned lines = 0, second_lines = 0, frames = 0, long_frames = 0;
    static double usual = 0, longest = 0; // ms
    static Counts before{}, minute_before{};
    static BbReaper::Totals minute_frees{};
    for (Thread& t : threads) {
        Measure(t);
    }
    const Counts counts = Read();
    const double took = last ? double(now - last) / 1e6 : 0;
    last = now;
    if (minute == 0) {
        minute = now;
        before = minute_before = counts;
        return;
    }
    const double limit = BbPace::Limit(), period = limit > 0 ? 1000 / limit : 1000.0 / 60;
    if (took < 1000) { // else a pause, or a load
        ++frames;
        longest = std::max(longest, took);
        if (usual > 0 && took > 1.4 * std::max(usual, period)) {
            ++long_frames;
            if (now / 1000000000ull != second) {
                second = now / 1000000000ull;
                second_lines = 0;
            }
            if (lines < 400 && second_lines++ < 2) {
                ++lines;
                const std::time_t clock = std::time(nullptr);
                std::tm at{};
                localtime_r(&clock, &at);
                Line line;
                line.Add("Hitch %02d:%02d:%02d: %.1f ms (usual %.1f); ran", at.tm_hour, at.tm_min, at.tm_sec, took, usual);
                double core_wait = 0;
                const char* sep = " ";
                for (const Thread& t : threads) {
                    if (t.known) {
                        line.Add("%s%s %.1f", sep, t.label, double(t.frame_ran) / 1e6);
                        core_wait = std::max(core_wait, double(t.frame_waited) / 1e6);
                        sep = ", ";
                    }
                }
                line.Add("%s", " ms");
                if (core_wait >= 0.5) {
                    line.Add(", one of them waited %.1f for a core", core_wait);
                }
                line.Add("; for the GPU %.1f ms, for the game's commands %.1f", double(Since(counts.gpu_wait, before.gpu_wait)) / 1e6,
                         double(Since(counts.idle, before.idle)) / 1e6);
                AddMemory(line, counts, before);
                std::printf("%s\n", line.text);
                std::fflush(stdout);
            }
        } else {
            usual += usual > 0 ? (took - usual) * 0.05 : took;
        }
    }
    before = counts;
    if (now - minute >= 60000000000ull) {
        const BbReaper::Totals frees = BbReaper::Done();
        Line line;
        line.Add("Hitches %.0f s: %u of %u frames over 1.4 times the usual %.1f ms, the longest %.0f", double(now - minute) / 1e9, long_frames, frames,
                 usual, longest);
        AddMemory(line, counts, minute_before);
        if (frees.frees != minute_frees.frees) {
            line.Add("; freed off the drawing thread %llu, %llu MB in %.1f ms", static_cast<unsigned long long>(frees.frees - minute_frees.frees),
                     static_cast<unsigned long long>((frees.bytes - minute_frees.bytes) >> 20), double(frees.ns - minute_frees.ns) / 1e6);
        }
        std::printf("%s\n", line.text);
        std::fflush(stdout);
        minute = now;
        minute_before = counts;
        minute_frees = frees;
        frames = long_frames = 0;
        longest = 0;
    }
}
} // namespace BbHitch
