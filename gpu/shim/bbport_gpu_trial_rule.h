// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: which way of recording the frames costs the phone the least, tried in the game itself (bbport_gpu_trial.h).
// No system calls here, so it is tested on a PC (tests/test_gpu_trial.cpp).
//
// The ways take turns of a few seconds, in another order every round: what the player looks at changes the work of a
// frame by more than the ways do, so a way is only compared with the others of the same round.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

class GpuTrial {
public:
    static constexpr int Ways = 3;
    /// 0: as before, 1: the new way, which holds unless another one is clearly better, 2: a variant of it.
    static constexpr int Usual = 1;

    explicit GpuTrial(bool third) : ways{third ? 3 : 2} {}

    /// The way to use now.
    [[nodiscard]] int Now() const {
        return done ? Best() : (turn + round) % ways;
    }
    [[nodiscard]] bool Done() const {
        return done;
    }
    /// About every second: the GPU's busy cycles (millions), the game's frames and the process's CPU time (ms) since the
    /// last look. `steady`: a game to look at, nothing else measuring, the same frame limit all along.
    void Look(double mcycles, double frames, double cpu_ms, bool steady) {
        if (done) {
            return;
        }
        if (!steady || frames <= 0 || mcycles <= 0) {
            // What an interrupted turn has so far is no longer comparable with the rest of its round.
            settle = 0;
            in_turn = 0;
            sum = {};
            if (++idle > 1800) {
                done = true; // half an hour without a game to look at
            }
            return;
        }
        if (++settle <= Settle) {
            return; // the GPU's counters still hold the way before
        }
        sum.cycles += mcycles;
        sum.frames += frames;
        sum.cpu += cpu_ms;
        if (++in_turn < Turn) {
            return;
        }
        const int way = Now();
        // What a frame takes of the battery, up to a factor: about 70% of it goes with the GPU's cycles, 30% with the CPU's
        // time (fitted to the power logs of a Galaxy S25 Ultra).
        cost[way] = std::pow(sum.cycles / sum.frames, 0.7) * std::pow(std::max(0.1, sum.cpu / sum.frames), 0.3);
        cycles[way] += sum.cycles;
        shown[way] += sum.frames;
        cpu[way] += sum.cpu;
        sum = {};
        settle = in_turn = 0;
        if (++turn == ways) {
            turn = 0;
            for (int i = 0; i < ways; ++i) {
                const double d = std::log(cost[i] / cost[Usual]);
                mean[i] += d;
                square[i] += d * d;
            }
            if (++round == Rounds) {
                done = true;
            }
        }
    }
    [[nodiscard]] int Best() const {
        int best = Usual;
        double least = 0;
        for (int i = 0; i < ways && round >= 4; ++i) {
            // By more than chance (two standard errors) and by 1.5% at least; the variant by 4%: without tiles more goes
            // through the memory, and the energy that takes shows in neither.
            const double gain = -Change(i);
            if (i != Usual && gain > (i == 2 ? 0.04 : 0.015) && gain > 2 * Error(i) && gain > least) {
                best = i;
                least = gain;
            }
        }
        return best;
    }
    /// How much more (or less) a frame costs than the usual way's, GPU and CPU together, 0.05: 5%.
    [[nodiscard]] double Change(int way) const {
        return round ? mean[way] / round : 0;
    }
    [[nodiscard]] double Error(int way) const {
        if (round < 2) {
            return 1;
        }
        const double m = mean[way] / round;
        return std::sqrt(std::max(0.0, square[way] / round - m * m) / (round - 1));
    }
    [[nodiscard]] double Cycles(int way) const {
        return shown[way] > 0 ? cycles[way] / shown[way] : 0;
    }
    [[nodiscard]] double Cpu(int way) const {
        return shown[way] > 0 ? cpu[way] / shown[way] : 0;
    }
    [[nodiscard]] int RoundsDone() const {
        return round;
    }
    [[nodiscard]] int Count() const {
        return ways;
    }

private:
    static constexpr int Settle = 2, Turn = 5, Rounds = 12;
    struct Sum {
        double cycles = 0, frames = 0, cpu = 0;
    };
    int ways, turn = 0, round = 0, settle = 0, in_turn = 0, idle = 0;
    bool done = false;
    Sum sum;
    std::array<double, Ways> cost{}, mean{}, square{}, cycles{}, shown{}, cpu{};
};
