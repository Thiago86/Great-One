// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: what a frame that took too long did (bbport_hitch.h).
#include "bbport_hitch.h"

#include "bbport_pace.h"
#include "bbport_reaper.h"
#include "bbport_toggles.h"
#include "video_core/renderer_vulkan/vk_gpu_time.h"

#include <fcntl.h>
#include <linux/sync_file.h>
#include <sys/ioctl.h>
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
#include <vector>

/// src/runtime_mainrec.c; absent in the tests.
extern "C" __attribute__((weak)) void runtime_mainrec_frame(std::uint64_t start_ns, std::uint64_t end_ns, std::uint64_t period_ns, int drop);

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

std::atomic<float> generation_ms{0};

/// When the sync file was signalled, CLOCK_MONOTONIC in ns; 0: not yet, or the kernel does not say.
u64 FenceTime(int fd) {
    std::array<sync_fence_info, 8> fences{};
    sync_file_info info{};
    info.num_fences = fences.size();
    info.sync_fence_info = reinterpret_cast<std::uintptr_t>(fences.data());
    if (ioctl(fd, SYNC_IOC_FILE_INFO, &info) != 0 || info.status <= 0) {
        return 0;
    }
    u64 at = 0;
    for (unsigned i = 0; i < std::min<unsigned>(info.num_fences, fences.size()); ++i) {
        at = std::max<u64>(at, fences[i].timestamp_ns);
    }
    return at;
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

bool TimeGeneration() {
    static unsigned frames = 0;
    return On() && frames++ % 32 == 0;
}

void Generation(int began, int done) {
    // The two of a second ago: the GPU is long done with them.
    static int before[2] = {-1, -1};
    if (before[0] >= 0 && before[1] >= 0) {
        const u64 from = FenceTime(before[0]), to = FenceTime(before[1]);
        if (from && to > from && to - from < 200'000'000ull) {
            const float ms = float(double(to - from) / 1e6), mean = generation_ms.load(std::memory_order_relaxed);
            generation_ms.store(mean > 0 ? mean + (ms - mean) * 0.2f : ms, std::memory_order_relaxed);
        }
    }
    for (int& fd : before) {
        if (fd >= 0) {
            close(fd);
        }
    }
    before[0] = began, before[1] = done;
}

void FrameSubmitted() {
    if (!On()) {
        return;
    }
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    const u64 now = u64(ts.tv_sec) * 1000000000ull + u64(ts.tv_nsec);
    std::scoped_lock lk{lock};
    static u64 last = 0, part = 0, second = 0;
    static unsigned lines = 0, long_frames = 0;
    static double usual = 0; // ms
    static std::vector<float> times; // of the game's frames in this part of the log, ms
    static Counts before{}, part_before{};
    static BbReaper::Totals part_frees{};
    for (Thread& t : threads) {
        Measure(t);
    }
    const Counts counts = Read();
    const u64 start = last;
    const double took = last ? double(now - last) / 1e6 : 0;
    last = now;
    if (part == 0) {
        part = now;
        before = part_before = counts;
        times.reserve(4096);
        return;
    }
    const double limit = BbPace::Limit(), period = limit > 0 ? 1000 / limit : 1000.0 / 60;
    bool told = false;
    if (took < 1000) { // else a pause, or a load
        times.push_back(float(took));
        if (usual > 0 && took > 1.4 * std::max(usual, period)) {
            ++long_frames;
            if (lines < 300 && now / 1000000000ull != second) { // one a second
                second = now / 1000000000ull;
                ++lines;
                told = true;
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
            usual += (took - usual) * 0.01; // a phone that got slower for good
        } else {
            usual += usual > 0 ? (took - usual) * 0.05 : took;
        }
    }
    before = counts;
    if (runtime_mainrec_frame) {
        runtime_mainrec_frame(start, now, u64(period * 1e6), told);
    }
    if (now - part >= 30000000000ull) {
        const BbReaper::Totals frees = BbReaper::Done();
        if (times.size() >= 30) {
            const double seconds = double(now - part) / 1e9;
            const std::size_t count = times.size();
            std::sort(times.begin(), times.end());
            const auto at = [&](double q) { return double(times[std::min(count - 1, std::size_t(q * double(count)))]); };
            Line line;
            line.Add("Frames %.0f s: the game's own %.1f a second (%.1f ms, 95%% within %.1f, longest %.0f), %u over 1.4 times the usual", seconds,
                     double(count) / seconds, at(0.5), at(0.95), double(times.back()), long_frames);
            line.Add("; the GPU's time %.1f ms for one of them and %.1f to generate", double(Vulkan::GpuTime::FrameMs()),
                     double(generation_ms.load(std::memory_order_relaxed)));
            AddMemory(line, counts, part_before);
            if (frees.frees != part_frees.frees) {
                line.Add("; freed off the drawing thread %llu, %llu MB in %.1f ms", static_cast<unsigned long long>(frees.frees - part_frees.frees),
                         static_cast<unsigned long long>((frees.bytes - part_frees.bytes) >> 20), double(frees.ns - part_frees.ns) / 1e6);
            }
            std::printf("%s\n", line.text);
            std::fflush(stdout);
        }
        part = now;
        part_before = counts;
        part_frees = frees;
        times.clear();
        long_frames = 0;
    }
}
} // namespace BbHitch
