// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: the GPU's time for each frame of the game, all the time: a timestamp where each submission of the game's
// begins and one where it ends (four a frame), read some frames later. What another process or frame generation runs
// between two submissions is not in it.
//
// Used by the game's pace (bbport_steady.h: how many frames a second the GPU can make) and by the trial of the ways to
// record a frame (bbport_gpu_trial.h). The kernel's own figures are no substitute: on a Galaxy S25 Ultra an app read a load of
// 27 to 97 % on one day and 0 on another. BB_GPU_TIME=0: off.
#pragma once

#include <array>
#include <atomic>
#include <deque>
#include <mutex>

#include "common/types.h"
#include "video_core/renderer_vulkan/vk_common.h"

namespace Vulkan {

class Instance;
class Scheduler;

class GpuTime {
public:
    /// Which way the frames are recorded (bbport_gpu_trial.h), noted with each frame's time.
    static inline std::atomic<u8> way{0};
    static constexpr u8 Mixed = 0xFF;

    struct Frame {
        float ms = 0;     ///< GPU time of the game's submissions
        float cpu_ms = 0; ///< CPU time of the whole process since the frame before
        u8 way = 0;       ///< Mixed: it changed in the frame
    };

    static void Init(const Instance& instance, Scheduler& game);
    /// The meter when `scheduler` is the game's, else null.
    static GpuTime* Get(const Scheduler* scheduler) noexcept {
        GpuTime* const meter = instance_ptr;
        return meter && scheduler == &meter->scheduler ? meter : nullptr;
    }

    /// First in a submission, last in one (its tick). On the thread that records.
    void Begin();
    void End(u64 tick);

    /// GPU milliseconds a frame, the mean of the last ones; 0: not known.
    static float FrameMs() noexcept {
        return smoothed.load(std::memory_order_relaxed);
    }
    /// Every frame's figures, from here on, for Take (any thread).
    static void Collecting(bool on);
    static bool Take(Frame& out);

private:
    GpuTime(const Instance& instance, Scheduler& scheduler);
    void Collect();

    static constexpr u32 Slots = 64;
    static inline GpuTime* instance_ptr = nullptr;
    static inline std::atomic<float> smoothed{0};
    static inline std::atomic<bool> collecting{false};
    static inline std::mutex frames_mutex;
    static inline std::deque<Frame> frames;

    struct Submission {
        u64 tick = 0;
        double cpu = 0;    ///< with the last one of a frame, while collecting: the process's CPU clock
        u8 way = 0;
        bool last = false; ///< the last one of a frame
    };
    vk::Device device;
    Scheduler& scheduler;
    vk::UniqueQueryPool pool;
    double period_ms = 0;
    std::array<Submission, Slots> slots{};
    u32 head = 0, tail = 0; ///< submissions begun, and read (mod Slots)
    bool open = false;
    u32 last_frame_number = 0;
    // Of the frame being added up.
    double sum = 0, last_cpu = 0;
    u64 last_end = 0;
    u8 frame_way = 0;
    bool frame_begun = false;
};

} // namespace Vulkan
