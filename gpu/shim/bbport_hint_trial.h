// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: which of the performance hint session's ways costs the CPU the lowest clocks (bbport_clock_cap.cpp,
// TryHints). No system calls here, so it is tested on a PC (tests/test_hint_trial.cpp).
//
// The ways take turns of 20 s, so that a change of scene hits all of them alike; the first looks of a turn still show
// the way before and do not count, nor does loading. After four rounds the way with the lowest mean clock wins, but
// only when it is clearly lower (4%) and the frame rate did not pay for it.
#pragma once

#include <array>

class HintTrial {
public:
    static constexpr int Ways = 3; ///< BbAdpf::Mode: as it is, efficient, none

    explicit HintTrial(bool efficient_offered) {
        tried = {true, efficient_offered, true};
    }

    /// The way to try now.
    int Now() const {
        return way;
    }
    bool Done() const {
        return done;
    }
    /// Every 2 s: the frame rate, the limit that holds and the CPU's mean clock in GHz (0: not known).
    void Look(double fps, double limit, double clock) {
        // Loading, a menu, the game in the background: the turn waits.
        if (fps < limit * 0.5 || clock <= 0) {
            if (++idle > 900) {
                done = true; // half an hour without a game to look at
            }
            return;
        }
        if (++in_turn > Settle) {
            clock_sum[way] += clock;
            fps_sum[way] += fps;
            ++looks[way];
            // A way that costs frames is not tried again.
            short_looks = fps < Fps(0) - 2 && way != 0 && looks[0] ? short_looks + 1 : 0;
            if (short_looks >= 3) {
                tried[way] = false;
                failed[way] = true;
                in_turn = Turn;
            }
        }
        if (in_turn >= Turn) {
            NextTurn();
        }
    }
    int Best() const {
        int best = 0;
        for (int i = 1; i < Ways; ++i) {
            if (!failed[i] && looks[i] && Fps(i) >= Fps(0) - 0.4 && Clock(i) < Clock(0) * 0.96 && Clock(i) < Clock(best)) {
                best = i;
            }
        }
        return best;
    }
    int Looks(int i) const {
        return looks[i];
    }
    double Clock(int i) const {
        return looks[i] ? clock_sum[i] / looks[i] : 0;
    }
    double Fps(int i) const {
        return looks[i] ? fps_sum[i] / looks[i] : 0;
    }

private:
    static constexpr int Settle = 2, Turn = 10, Rounds = 4; ///< looks, looks, turns of each way

    void NextTurn() {
        in_turn = short_looks = 0;
        do {
            if (++way == Ways) {
                way = 0;
                if (++round == Rounds) {
                    done = true;
                    return;
                }
            }
        } while (!tried[way]);
    }

    std::array<bool, Ways> tried{}, failed{};
    std::array<double, Ways> clock_sum{}, fps_sum{};
    std::array<int, Ways> looks{};
    int way = 0, in_turn = 0, round = 0, short_looks = 0, idle = 0;
    bool done = false;
};
