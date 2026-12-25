// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: when the frame limit steps down to 24 and back to 30 (bbport_pace.h). No system calls here, so the rule
// is tested on a PC (tests/test_pace.cpp).
//
// One look every 2 s: the frame rate since the last look and the GPU's load.
//   30 -> 24: over 20 s at most 26.5 frames a second came while the GPU was busy nearly all the time. The GPU cannot
//             make 30 now (a hot phone lowers its clock): the player has 21 to 26 anyway, unevenly.
//   24 -> 30: after a while at 24 the GPU has idle time enough for a quarter more frames. A return that did not last
//             doubles the next while.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>

namespace BbPace {

class Rule {
public:
    static constexpr unsigned High = 30, Low = 24;

    /// A look: frames a second since the last one, the GPU's load in % (-1: not known). Returns the limit from now on.
    unsigned Step(double fps, int gpu_busy) {
        ++looks_here;
        // Loading, a menu, the app coming back, a phone that hides the GPU's load: nothing to judge by.
        if (gpu_busy < 0 || fps < 12) {
            count = 0;
            return limit;
        }
        fps_seen[next % Window] = fps;
        busy_seen[next % Window] = gpu_busy;
        ++next;
        count = std::min(count + 1, Window);
        if (count < Window) {
            return limit;
        }
        const double mean_fps = Mean(fps_seen), mean_busy = Mean(busy_seen);
        if (limit == High) {
            const auto short_looks = std::ranges::count_if(fps_seen, [](double f) { return f < 27.5; });
            if (mean_fps <= 26.5 && mean_busy >= 88 && short_looks >= int(Window) - 2) {
                // Back down soon after going up: it was too early.
                stay = looks_here < 90 && returned ? std::min(stay * 2, 360) : 45;
                Move(Low);
            }
        } else if (looks_here >= stay && mean_busy <= 78 && mean_fps >= Low - 1) {
            // 30 FPS take 30/24 of this load: 78% becomes 98% at the same clock, which has room to rise by now.
            returned = true;
            Move(High);
        }
        return limit;
    }
    double SeenFps() const { return Mean(fps_seen); }
    double SeenBusy() const { return Mean(busy_seen); }

private:
    static constexpr std::size_t Window = 10;

    static double Mean(const std::array<double, Window>& v) {
        double sum = 0;
        for (const double x : v) sum += x;
        return sum / double(v.size());
    }
    void Move(unsigned to) {
        limit = to;
        count = 0;
        looks_here = 0;
    }

    unsigned limit = High;
    std::array<double, Window> fps_seen{}, busy_seen{};
    std::size_t next = 0, count = 0;
    int looks_here = 0;    ///< looks since the limit last moved
    int stay = 45;         ///< looks at 24 before 30 is tried again (90 s)
    bool returned = false; ///< 30 was tried again this session
};

} // namespace BbPace
