// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: when the CPU's clock ceiling moves (bbport_clock_cap.h). No system calls here, so the rule is
// tested on a PC (tests/test_clock_cap.cpp).
//
// One look every 2 s: the frame rate since the last look and the GPU's load. The ceiling starts once the game
// has held its frame limit for 10 s, goes down a level where the frame rate does not notice, and up a level where
// that brings frames back. Each move is a trial, judged by the frame rate after it and undone when it was wrong;
// after a failed one the next waits, longer each time. Loading (few frames, an idle GPU) lifts the ceiling.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>

namespace BbClockCap {

class Rule {
public:
    /// Ceilings in MHz, the loosest first; 0: none.
    static constexpr std::array<int, 6> Levels = {0, 2600, 2300, 2000, 1800, 1600};
    static constexpr int Start = 3;

    explicit Rule(double frame_limit) : limit{frame_limit} {}

    /// A look: frames a second since the last one, the GPU's load in % (-1: not known). Returns the ceiling.
    int Step(double fps, int gpu_busy) {
        if (wait_faster > 0) --wait_faster;
        if (wait_slower > 0) --wait_slower;
        // Loading, a menu change, the app coming back: the CPU works alone, as fast as it can.
        if (fps < limit * 0.5 && gpu_busy < 80) {
            if (level != 0) resume = trial == Trial::None ? level : before_level;
            level = 0, settled = 0, trial = Trial::None, count = 0;
            return Levels[level];
        }
        if (level == 0 && trial == Trial::None) {
            settled = fps >= limit * 0.9 ? settled + 1 : 0;
            if (settled >= 5) {
                Move(resume);
                wait_slower = 10;
            }
            return Levels[level];
        }
        Note(fps);
        switch (trial) {
        case Trial::Faster:
            // The first look after a move still holds frames from before it.
            if (count >= looks) {
                if (Average(looks - 1) < before_fps + gain) {
                    Move(before_level);
                    wait_faster = faster_pause;
                    faster_pause = std::min(faster_pause * 2, 240);
                } else {
                    count = 0;
                    wait_slower = 60;
                    faster_pause = 30;
                }
                trial = Trial::None;
            }
            break;
        case Trial::Slower:
            if (count >= looks) {
                if (Average(looks - 1) < before_fps - gain) {
                    Move(before_level);
                    wait_slower = slower_pause;
                    slower_pause = std::min(slower_pause * 2, 240);
                } else {
                    count = 0;
                    wait_slower = 10;
                    slower_pause = 60;
                }
                trial = Trial::None;
            }
            break;
        case Trial::None:
            if (count >= 3 && Average(3) < limit - 2.5) {
                // Too few frames. Where the GPU is the limit a faster CPU gives none, only heat.
                if (gpu_busy >= 92) {
                    if (level + 1 < int(Levels.size()) && wait_slower == 0) Try(Trial::Slower, level + 1, 3, 6, 0.4);
                } else if (level > 0 && wait_faster == 0) {
                    Try(Trial::Faster, level - 1, 3, 3, 0.8);
                }
            } else if (count >= Window) {
                // A frame or so missing: the ceiling may be why.
                if (Average(Window) < limit - 1.0 && gpu_busy < 92 && level > 0 && wait_faster == 0) {
                    Try(Trial::Faster, level - 1, Window, 6, 0.5);
                } else if (Average(Window) >= limit - 1.5 && level + 1 < int(Levels.size()) && wait_slower == 0) {
                    Try(Trial::Slower, level + 1, Window, 6, 0.4);
                }
            }
            break;
        }
        return Levels[level];
    }

private:
    enum class Trial { None, Faster, Slower };
    static constexpr int Window = 10;

    void Note(double fps) {
        samples[std::size_t(next++) % samples.size()] = fps;
        count = std::min(count + 1, int(samples.size()));
    }
    /// The average of the last n looks at this ceiling.
    double Average(int n) const {
        double sum = 0;
        for (int i = 1; i <= n; ++i) sum += samples[std::size_t(next - i) % samples.size()];
        return sum / n;
    }
    void Move(int to) {
        level = to;
        count = 0;
    }
    /// A trial of ceiling `to`: the average of the last `over` looks is what it is judged against, after
    /// `for_looks` looks; faster must bring `by` frames a second, slower may cost as many.
    void Try(Trial what, int to, int over, int for_looks, double by) {
        before_fps = Average(over);
        before_level = level;
        looks = for_looks, gain = by;
        trial = what;
        Move(to);
    }

    double limit;
    int level = 0, resume = Start;
    int settled = 0; ///< looks in a row at the frame limit without a ceiling
    Trial trial = Trial::None;
    int before_level = 0;
    double before_fps = 0, gain = 0;
    int looks = 0;
    int wait_faster = 0, wait_slower = 0;     ///< looks until the next trial
    int faster_pause = 30, slower_pause = 60; ///< that wait after the next failure
    std::array<double, Window> samples{};
    int count = 0;       ///< looks since the ceiling last moved, up to Window
    unsigned next = 0;
};

} // namespace BbClockCap
