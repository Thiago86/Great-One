// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: which way of recording the frames costs the phone the least, tried in the game itself (bbport_gpu_trial.h).
// No system calls here, so it is tested on a PC (tests/test_gpu_trial.cpp).
//
// The ways take turns of a few frames, so all of them see nearly the same picture: what the player looks at changes the
// work of a frame by far more than the ways do. A round is one turn of each, in another order every time, and a way is
// only compared with the others of its round.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

class GpuTrial {
public:
    static constexpr int Ways = 3;
    /// 0: as before, 1: the new way, which holds unless another one is clearly better, 2: a variant of it.
    static constexpr int Usual = 1;
    static constexpr int Rounds = 40;

    explicit GpuTrial(bool third) : ways{third ? 3 : 2} {}

    /// The way to record with now.
    [[nodiscard]] int Now() const {
        return done ? Best() : warm > 0 ? Usual : Order(round, turn);
    }
    [[nodiscard]] bool Done() const {
        return done;
    }
    /// A frame, some frames after it was recorded: with which way, the GPU's time and the process's CPU time for it.
    void Frame(int way, double gpu_ms, double cpu_ms) {
        if (done) {
            return;
        }
        if (gpu_ms < 4 || cpu_ms <= 0) {
            Break(); // a menu, a loading screen: says nothing about the ways
            return;
        }
        if (warm > 0) {
            --warm;
            return;
        }
        if (way != Now()) {
            return; // from before the turn, or the way changed in the middle of it
        }
        if (++in_turn <= Settle) {
            return;
        }
        gpu.push_back(gpu_ms);
        cpu.push_back(cpu_ms);
        if (gpu.size() < Turn) {
            return;
        }
        const double g = Median(gpu), c = Median(cpu);
        // What a frame takes of the battery, up to a factor: about 70% of it goes with the GPU's time, 30% with the CPU's
        // (fitted to the power logs of a Galaxy S25 Ultra).
        cost[way] = std::pow(g, 0.7) * std::pow(c, 0.3);
        turn_gpu[way] = g, turn_cpu[way] = c;
        NextTurn();
        if (++turn < ways) {
            return;
        }
        turn = 0;
        for (int i = 0; i < ways; ++i) {
            // One look at a new area must not decide it.
            const double d = std::clamp(std::log(cost[i] / cost[Usual]), -0.25, 0.25);
            mean[i] += d;
            square[i] += d * d;
            sum_gpu[i] += turn_gpu[i], sum_cpu[i] += turn_cpu[i];
        }
        done = ++round == Rounds;
    }
    /// What was measured last is not comparable with what comes next: the round starts again, after a while.
    void Break() {
        if (!done) {
            turn = 0;
            warm = std::max(warm, 60);
            NextTurn();
        }
    }
    /// No more of it: the usual way, unless the rounds so far say otherwise.
    void Stop() {
        done = true;
    }
    [[nodiscard]] int Best() const {
        int best = Usual;
        double least = 0;
        for (int i = 0; i < ways && round >= 12; ++i) {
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
    [[nodiscard]] double Change(int way) const { return round ? mean[way] / round : 0; }
    [[nodiscard]] double Error(int way) const {
        if (round < 2) {
            return 1;
        }
        const double m = mean[way] / round;
        return std::sqrt(std::max(0.0, square[way] / round - m * m) / (round - 1));
    }
    [[nodiscard]] double Gpu(int way) const { return round ? sum_gpu[way] / round : 0; }
    [[nodiscard]] double Cpu(int way) const { return round ? sum_cpu[way] / round : 0; }
    [[nodiscard]] int RoundsDone() const { return round; }
    [[nodiscard]] int Count() const { return ways; }

private:
    static constexpr std::size_t Turn = 8;
    static constexpr int Settle = 2;

    /// Every order comes equally often.
    [[nodiscard]] int Order(int in_round, int at) const {
        static constexpr int three[6][3] = {{1, 0, 2}, {2, 0, 1}, {0, 2, 1}, {1, 2, 0}, {2, 1, 0}, {0, 1, 2}};
        return ways == 3 ? three[in_round % 6][at] : (in_round + at + 1) % 2;
    }
    static double Median(std::vector<double>& v) {
        std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
        return v[v.size() / 2];
    }
    void NextTurn() {
        in_turn = 0;
        gpu.clear();
        cpu.clear();
    }

    int ways, turn = 0, round = 0, in_turn = 0;
    int warm = 600; ///< the start of a game is loading, and shaders seen for the first time
    bool done = false;
    std::vector<double> gpu, cpu;
    std::array<double, Ways> cost{}, turn_gpu{}, turn_cpu{}, mean{}, square{}, sum_gpu{}, sum_cpu{};
};
