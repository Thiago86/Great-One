// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: which way of recording the frames costs the phone the least (bbport_gpu_trial.h).
#include "bbport_gpu_trial.h"

#include "bbport_gpu_trial_rule.h"
#include "bbport_pace.h"
#include "video_core/renderer_vulkan/vk_gpu_profiler.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"

#include <fcntl.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace BbGpuTrial {
namespace {
std::atomic<std::uint64_t> frames{0};

double Clock(clockid_t id) {
    timespec ts{};
    clock_gettime(id, &ts);
    return double(ts.tv_sec) + double(ts.tv_nsec) / 1e9;
}

/// Every number in the file (up to 1 KiB of it); empty when it cannot be read.
std::vector<double> Numbers(const std::string& path) {
    std::vector<double> out;
    const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return out;
    }
    char text[1024];
    const ssize_t n = read(fd, text, sizeof(text) - 1);
    close(fd);
    if (n <= 0) {
        return out;
    }
    text[n] = 0;
    for (const char* at = text; *at;) {
        char* end = nullptr;
        const double value = std::strtod(at, &end);
        if (end == at) {
            ++at;
            continue;
        }
        out.push_back(value);
        at = end;
    }
    return out;
}

/// The cycles the GPU was busy with. The kernel counts the busy time at each clock (gpu_clock_stats); where an app may
/// not read that, the load of the last second times the mean of the clocks seen in it.
class Meter {
public:
    bool Open() {
        mhz = Numbers(Dir + "freq_table_mhz");
        if (mhz.empty()) {
            mhz = Numbers(Dir + "gpu_available_frequencies");
            for (double& f : mhz) {
                f /= 1e6;
            }
        }
        exact = !mhz.empty() && Numbers(Dir + "gpu_clock_stats").size() == mhz.size();
        if (exact) {
            last = Numbers(Dir + "gpu_clock_stats");
            return true;
        }
        for (const char* name : {"gpuclk", "clock_mhz", "devfreq/cur_freq"}) {
            if (!Numbers(Dir + name).empty()) {
                clock_file = Dir + name;
                break;
            }
        }
        return !clock_file.empty() && !Numbers(Dir + "gpu_busy_percentage").empty();
    }
    [[nodiscard]] bool Exact() const {
        return exact;
    }
    /// Between two readings, some ten times a second.
    void Poll() {
        if (exact) {
            return;
        }
        if (const auto v = Numbers(clock_file); !v.empty() && v[0] > 0) {
            clock_sum += v[0] > 1e6 ? v[0] / 1e6 : v[0];
            ++clocks;
        }
    }
    /// Millions of cycles since the last reading, `seconds` ago.
    double Read(double seconds) {
        if (exact) {
            const auto now = Numbers(Dir + "gpu_clock_stats");
            double cycles = 0;
            if (now.size() == last.size()) {
                for (std::size_t i = 0; i < now.size(); ++i) {
                    cycles += std::max(0.0, now[i] - last[i]) * mhz[i] / 1e6; // us at MHz
                }
                last = now;
            }
            return cycles;
        }
        const auto busy = Numbers(Dir + "gpu_busy_percentage");
        const double clock = clocks ? clock_sum / clocks : 0;
        clock_sum = 0;
        clocks = 0;
        return busy.empty() ? 0 : busy[0] / 100 * clock * seconds;
    }

private:
    const std::string Dir = "/sys/class/kgsl/kgsl-3d0/";
    std::vector<double> mhz, last;
    std::string clock_file;
    bool exact = false;
    double clock_sum = 0;
    int clocks = 0;
};

/// Turnip watches the file: "sysmem" draws every pass straight into memory, empty leaves the choice to the driver.
void Tiles(const char* file, bool on) {
    if (!file) {
        return;
    }
    const int fd = open(file, O_WRONLY | O_TRUNC | O_CLOEXEC);
    if (fd < 0) {
        return;
    }
    if (!on) {
        static_cast<void>(!write(fd, "sysmem", 6));
    }
    close(fd);
}

void Use(int way, const char* driver_file) {
    Vulkan::Scheduler::SetSplitPasses(way != 0);
    static int before = 1;
    if ((way == 2) != (before == 2)) {
        Tiles(driver_file, way != 2);
    }
    before = way;
}

void Run() {
    pthread_setname_np(pthread_self(), "bb:GpuTrial");
    static const char* const names[] = {"passes ended by copies, as before", "whole passes", "whole passes without tiles"};
    const char* driver_file = std::getenv("TU_DEBUG_FILE");
    if (driver_file && access(driver_file, W_OK) != 0) {
        driver_file = nullptr;
    }
    Meter meter;
    if (!meter.Open()) {
        std::printf("GPU trial: none (this phone does not show an app its GPU's load): whole passes\n");
        std::fflush(stdout);
        return;
    }
    std::printf("GPU trial: on (%s%s)\n", meter.Exact() ? "busy time by clock" : "load and clock",
                driver_file ? "" : "; the driver's tiles stay as they are");
    std::fflush(stdout);
    GpuTrial trial{driver_file != nullptr};
    int way = GpuTrial::Usual, told = 0;
    // The start of a game is loading, and shaders seen for the first time.
    std::this_thread::sleep_for(std::chrono::seconds(20));
    std::uint64_t count = frames.load();
    double at = Clock(CLOCK_MONOTONIC), cpu = Clock(CLOCK_PROCESS_CPUTIME_ID);
    meter.Read(1);
    unsigned limit = BbPace::Limit();
    while (!trial.Done()) {
        if (trial.Now() != way) {
            way = trial.Now();
            Use(way, driver_file);
        }
        bool steady = true;
        for (int i = 0; i < 10; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            meter.Poll();
            steady &= Vulkan::GpuProfiler::Get() == nullptr && BbPace::Limit() == limit;
        }
        limit = BbPace::Limit();
        const std::uint64_t now_count = frames.load();
        const double now = Clock(CLOCK_MONOTONIC), now_cpu = Clock(CLOCK_PROCESS_CPUTIME_ID);
        const double seconds = now - at, shown = double(now_count - count);
        steady &= shown >= seconds * std::max(8.0, limit * 0.3) && seconds < 1.5;
        // A frame of the game's world costs 10 million cycles and more here; a menu's says nothing about the ways.
        const double cycles = meter.Read(seconds);
        steady &= cycles >= 5 * shown;
        trial.Look(cycles, shown, (now_cpu - cpu) * 1000, steady);
        count = now_count, at = now, cpu = now_cpu;
        if (trial.RoundsDone() == 6 && told++ == 0) {
            std::printf("GPU trial: half way: %.2f M cycles and %.1f ms of CPU a frame with whole passes, %.2f and %.1f as before\n",
                        trial.Cycles(1), trial.Cpu(1), trial.Cycles(0), trial.Cpu(0));
            std::fflush(stdout);
        }
    }
    way = trial.Now();
    Use(way, driver_file);
    std::string line = "GPU trial: " + std::to_string(trial.RoundsDone()) + " rounds; a frame costs";
    for (int i = 0; i < trial.Count(); ++i) {
        char text[200];
        std::snprintf(text, sizeof(text), "%s %.2f M cycles and %.1f ms of CPU with %s (together %+.1f%%, give or take %.1f)", i ? ";" : "",
                      trial.Cycles(i), trial.Cpu(i), names[i], 100 * trial.Change(i), 200 * trial.Error(i));
        line += text;
    }
    std::printf("%s. From now on: %s\n", line.c_str(), names[way]);
    std::fflush(stdout);
}
} // namespace

void FrameSubmitted() {
    static const bool wanted = [] {
        const char* env = std::getenv("BB_GPU_TRIAL");
        if ((env && env[0] == '0') || !Vulkan::Scheduler::SplitPassesWanted()) {
            return false;
        }
        std::thread(Run).detach();
        return true;
    }();
    if (wanted) {
        frames.fetch_add(1, std::memory_order_relaxed);
    }
}
} // namespace BbGpuTrial
