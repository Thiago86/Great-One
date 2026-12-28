// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: how many frames the screen gets for each of the game's, so that it has a new one at every refresh
// (bbport_steady.h). No system calls and no clock here, so the rule is tested on a PC (tests/test_steady.cpp).
//
// With frame generation x2 every frame of the game is worth two refreshes, 33.3 ms. When the GPU takes 35 for one, the
// screen runs dry about every tenth frame and shows the same picture twice: 60, 57, 50, 60 on the counter, all the time.
// A frame of the game that comes later than its share is worth three refreshes instead, with two generated frames
// before it. How much later is known in advance: the display's clock and what it still has to show say when the next
// frame is due, the last frames say when it will be ready. What is left between the two is the reserve. It is kept
// between `margin` (what the frames' times vary by, learnt) and about one refresh more.
//
// Times are milliseconds on one clock. All of it runs on the present thread, but for Period.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace BbSteady {

class Rule {
public:
    struct Setup {
        double refresh = 1000.0 / 60; ///< a frame's time on the screen
        unsigned usual = 2;           ///< frames for each of the game's, that one included, when it is on time
        unsigned most = 4;            ///< and at most

        bool operator==(const Setup&) const = default;
    };

    void Use(const Setup& next) {
        if (next == setup) {
            return;
        }
        const bool display = next.refresh != setup.refresh;
        setup = next;
        if (display) {
            Restart();
            refresh = setup.refresh;
        }
    }
    [[nodiscard]] const Setup& Now() const {
        return setup;
    }

    /// Nothing known of the display any more: a new set of buffers, the app gone and back.
    void Restart() {
        shown_number = handed_number = 0;
        in_a_row = 0;
        odd = 0;
        prev_ready = 0;
        reserve = NAN;
    }

    /// The display took frame `number` at `ms` (the app's word, some milliseconds later).
    void Shown(std::uint64_t number, double ms) {
        if (shown_number == 0 || number <= shown_number || ms - shown_ms > 400 || ms < shown_ms) {
            grid = ms;
            in_a_row = 0;
            odd = 0;
        } else {
            const double since = ms - grid;
            if (since < 0.7 * refresh) {
                // Faster than the frames are meant to come: not a rhythm to plan by.
                grid = ms;
                in_a_row = 0;
                odd = std::min(odd + 1, 20);
            } else {
                const double steps = std::max(1.0, std::round(since / refresh));
                const double off = since - steps * refresh;
                const bool between = std::abs(off) > 0.3 * refresh; // a late frame, on a display that refreshes more often
                grid = between ? ms : grid + steps * refresh + 0.2 * off;
                in_a_row = std::min(in_a_row + 1, 1000);
                odd = std::max(odd - 1, 0);
                if (steps == 1 && !between) {
                    refresh = std::clamp(refresh + 0.005 * off, setup.refresh * 0.98, setup.refresh * 1.02);
                } else if (steps <= 8) {
                    // It had nothing new for a while: more in reserve from now on.
                    waits += std::max(1u, unsigned(steps) - 1);
                    margin = std::min(margin + Up, MostMargin());
                }
            }
        }
        shown_number = number;
        shown_ms = ms;
    }

    /// The first of the frames handed over with Handed was complete on the GPU at `ms`; `started`: Next's time then.
    void Ready(double started, double ms) {
        ms = std::max(ms, started); // a fence the driver had complete already may carry any time
        delay += (std::min(ms - started, 120.0) - delay) * 0.25;
        if (prev_ready > 0) {
            const double took = ms - prev_ready;
            if (took > 5 && took < 100) {
                frame += (took - frame) * 0.25;
            }
        }
        prev_ready = ms;
    }

    /// Whether the display's rhythm is known, so that Next plans by it and the frames can go to the app at once.
    [[nodiscard]] bool Follows(double now) const {
        return in_a_row >= 8 && odd < 4 && now - shown_ms < 400;
    }

    /// The present thread starts on a frame of the game: how many the screen gets for it, that one included.
    unsigned Next(double now) {
        margin = std::max(margin - Down, LeastMargin());
        if (!Follows(now)) {
            reserve = NAN;
            return setup.usual;
        }
        // When the display wants the frame after the last one it was given.
        double due = grid + double(handed_number > shown_number ? handed_number - shown_number + 1 : 1) * refresh;
        const double ready = now + delay + Lead;
        if (ready > due) {
            due += std::ceil((ready - due) / refresh) * refresh; // late already: the refresh after that
        }
        const double next_ready = ready + frame;
        unsigned count = setup.usual;
        while (count < setup.most && due + count * refresh - next_ready < margin) {
            ++count;
        }
        reserve = due + count * refresh - next_ready;
        return count;
    }

    /// The frames up to `number` are the app's now.
    void Handed(std::uint64_t number) {
        handed_number = number;
    }

    /// The game's frame time at the limit, `usual` by the limit alone: a little less while the reserve is small (a late
    /// frame is caught up), a little more while it is large (what it holds is a delay for the player's controls). At the
    /// limit this ties the game to the display's own clock.
    [[nodiscard]] double Period(double usual) const {
        if (std::isnan(reserve)) {
            return usual;
        }
        return usual + std::clamp(0.15 * (reserve - margin - 6), -0.1 * usual, 0.04 * usual);
    }

    [[nodiscard]] double Reserve() const { return reserve; }
    [[nodiscard]] double Margin() const { return margin; }
    [[nodiscard]] double Refresh() const { return refresh; }
    [[nodiscard]] double Delay() const { return delay; }
    [[nodiscard]] double FrameTime() const { return frame; }
    [[nodiscard]] std::uint64_t LastShown() const { return shown_number; }
    /// Refreshes that had nothing new to show, since the start.
    [[nodiscard]] std::uint64_t Waits() const { return waits; }

private:
    /// Before the display takes a frame, it has to be complete, and the app has to have it.
    static constexpr double Lead = 1.5;
    static constexpr double Up = 3, Down = 0.005;
    [[nodiscard]] double LeastMargin() const { return std::min(8.0, 0.5 * setup.refresh); }
    [[nodiscard]] double MostMargin() const { return std::min(16.0, 1.2 * setup.refresh); }

    Setup setup{};
    double refresh = setup.refresh;                       ///< as measured
    double grid = 0, shown_ms = 0;                        ///< when the display took the last frame: smoothed, and as told
    std::uint64_t shown_number = 0, handed_number = 0;
    int in_a_row = 0, odd = 0;
    double delay = 30, frame = 1000.0 / 30;               ///< from Next to complete; from one of the game's frames to the next
    double prev_ready = 0;
    double margin = 8, reserve = NAN;
    std::uint64_t waits = 0;
};

} // namespace BbSteady
