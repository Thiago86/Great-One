// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: the GPU's time for each frame of the game (vk_gpu_time.h).
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>

#include "bbport_toggles.h"
#include "video_core/renderer_vulkan/vk_gpu_time.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"

namespace Vulkan {

namespace {
double ProcessCpuMs() {
    timespec ts{};
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    return double(ts.tv_sec) * 1e3 + double(ts.tv_nsec) / 1e6;
}
} // namespace

void GpuTime::Init(const Instance& instance, Scheduler& game) {
    const char* env = std::getenv("BB_GPU_TIME");
    if (instance_ptr || (env && env[0] == '0')) {
        return;
    }
    const vk::PhysicalDevice physical = instance.GetPhysicalDevice();
    const auto families = physical.getQueueFamilyProperties();
    const u32 family = instance.GetGraphicsQueueFamilyIndex();
    if (physical.getProperties().limits.timestampPeriod <= 0.0f || family >= families.size() ||
        families[family].timestampValidBits < 36 || !instance.IsHostQueryResetSupported()) {
        std::printf("GPU time: not known (this driver has no timestamps for it)\n");
        return;
    }
    instance_ptr = new GpuTime(instance, game);
}

GpuTime::GpuTime(const Instance& instance, Scheduler& scheduler_)
    : device{instance.GetDevice()}, scheduler{scheduler_} {
    pool = Check<"create the frame time query pool">(
        device.createQueryPoolUnique({.queryType = vk::QueryType::eTimestamp, .queryCount = Slots * 2}));
    device.resetQueryPool(*pool, 0, Slots * 2);
    period_ms = double(instance.GetPhysicalDevice().getProperties().limits.timestampPeriod) / 1e6;
}

void GpuTime::Begin() {
    if (open || head - tail >= Slots) {
        return; // the GPU is that far behind: this submission is not measured
    }
    open = true;
    slots[head % Slots].way = way.load(std::memory_order_relaxed);
    scheduler.Record([pool = *pool, query = head % Slots * 2](vk::CommandBuffer cmdbuf) {
        cmdbuf.writeTimestamp2(vk::PipelineStageFlagBits2::eTopOfPipe, pool, query);
    });
}

void GpuTime::End(u64 tick) {
    if (open) {
        open = false;
        Submission& s = slots[head % Slots];
        scheduler.Record([pool = *pool, query = head % Slots * 2 + 1](vk::CommandBuffer cmdbuf) {
            cmdbuf.writeTimestamp2(vk::PipelineStageFlagBits2::eAllCommands, pool, query);
        });
        s.tick = tick;
        if (s.way != way.load(std::memory_order_relaxed)) {
            s.way = Mixed;
        }
        // Presenter::PrepareFrame counts the frame just before it sends its last submission.
        const u32 number = BbStats::frame_number.load(std::memory_order_relaxed);
        s.last = number != last_frame_number;
        last_frame_number = number;
        s.cpu = s.last && collecting.load(std::memory_order_relaxed) ? ProcessCpuMs() : 0;
        ++head;
    }
    Collect();
}

void GpuTime::Collect() {
    const Semaphore* const done = scheduler.GetWorkSemaphore();
    while (tail != head) {
        const u32 slot = tail % Slots;
        const Submission& s = slots[slot];
        if (!done->IsFree(s.tick)) {
            return;
        }
        std::array<u64, 2> stamps{};
        const auto result = device.getQueryPoolResults(*pool, slot * 2, 2, sizeof(stamps), stamps.data(), sizeof(u64),
                                                       vk::QueryResultFlagBits::e64);
        if (result == vk::Result::eNotReady) {
            return;
        }
        const bool good = result == vk::Result::eSuccess && stamps[1] >= stamps[0];
        if (good) {
            // The front end reads a submission's first command while the one before is still drawn.
            const u64 from = std::max(stamps[0], std::min(last_end, stamps[1]));
            sum += double(stamps[1] - from) * period_ms;
            last_end = stamps[1];
        }
        if (!frame_begun) {
            frame_begun = true;
            frame_way = s.way;
        } else if (frame_way != s.way) {
            frame_way = Mixed;
        }
        if (s.last) {
            if (sum > 0.05 && sum < 1000) {
                const float before = smoothed.load(std::memory_order_relaxed);
                smoothed.store(before > 0 ? before + (float(sum) - before) * 0.2f : float(sum), std::memory_order_relaxed);
                if (s.cpu > 0) {
                    if (last_cpu > 0) {
                        std::scoped_lock lock{frames_mutex};
                        if (frames.size() < 256) {
                            frames.push_back({float(sum), float(s.cpu - last_cpu), frame_way});
                        }
                    }
                }
            }
            last_cpu = s.cpu;
            sum = 0;
            frame_begun = false;
        }
        device.resetQueryPool(*pool, slot * 2, 2);
        ++tail;
    }
}

void GpuTime::Collecting(bool on) {
    std::scoped_lock lock{frames_mutex};
    frames.clear();
    collecting.store(on, std::memory_order_relaxed);
}

bool GpuTime::Take(Frame& out) {
    std::scoped_lock lock{frames_mutex};
    if (frames.empty()) {
        return false;
    }
    out = frames.front();
    frames.pop_front();
    return true;
}

} // namespace Vulkan
