// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: which way of recording the frames costs the phone the least (bbport_gpu_trial.h).
#include "bbport_gpu_trial.h"

#include "bbport_gpu_trial_rule.h"
#include "video_core/renderer_vulkan/vk_gpu_profiler.h"
#include "video_core/renderer_vulkan/vk_gpu_time.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"

#include <fcntl.h>
#include <pthread.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

namespace BbGpuTrial {
namespace {
std::atomic<std::uint64_t> frames{0};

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
    static int before = GpuTrial::Usual;
    Vulkan::GpuTime::way.store(static_cast<std::uint8_t>(way), std::memory_order_relaxed);
    Vulkan::Scheduler::SetSplitPasses(way != 0);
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
    GpuTrial trial{driver_file != nullptr};
    int way = GpuTrial::Usual, told = 0;
    Use(way, driver_file);
    std::printf("GPU trial: on, starting with %s%s\n", names[way], driver_file ? "" : "; the driver's tiles stay as they are");
    std::fflush(stdout);
    Vulkan::GpuTime::Collecting(true);
    std::uint64_t last = frames.load(), without = 0;
    while (!trial.Done()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        const std::uint64_t now = frames.load();
        without += now - last;
        last = now;
        // The GPU's sample ends passes of its own to time them.
        const bool sampling = Vulkan::GpuProfiler::Get() != nullptr;
        for (Vulkan::GpuTime::Frame frame; !trial.Done() && Vulkan::GpuTime::Take(frame);) {
            without = 0;
            if (sampling) {
                trial.Break();
            } else {
                trial.Frame(frame.way, frame.ms, frame.cpu_ms);
            }
        }
        if (without > 900) {
            std::printf("GPU trial: none (the driver does not say how long a frame took)\n");
            trial.Stop();
        }
        if (trial.Now() != way) {
            way = trial.Now();
            Use(way, driver_file);
        }
        if (trial.RoundsDone() == GpuTrial::Rounds / 2 && told++ == 0) {
            std::printf("GPU trial: half way: %.2f ms of the GPU and %.1f of CPU a frame with whole passes, %.2f and %.1f as before\n",
                        trial.Gpu(1), trial.Cpu(1), trial.Gpu(0), trial.Cpu(0));
            std::fflush(stdout);
        }
    }
    Vulkan::GpuTime::Collecting(false);
    way = trial.Now();
    Use(way, driver_file);
    std::string line = "GPU trial: " + std::to_string(trial.RoundsDone()) + " rounds; a frame costs";
    for (int i = 0; i < trial.Count(); ++i) {
        char text[200];
        std::snprintf(text, sizeof(text), "%s %.2f ms of the GPU and %.1f of CPU with %s (together %+.1f%%, give or take %.1f)", i ? ";" : "",
                      trial.Gpu(i), trial.Cpu(i), names[i], 100 * trial.Change(i), 200 * trial.Error(i));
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
