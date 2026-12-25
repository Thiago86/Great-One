// SPDX-License-Identifier: GPL-3.0-or-later
// The trial of the ways to record a frame (gpu/shim/bbport_gpu_trial_rule.h) on made-up games.
//   clang++ -std=c++20 -UNDEBUG -Igpu/shim tests/test_gpu_trial.cpp -o gpu-trial-test && ./gpu-trial-test
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <random>

#include "bbport_gpu_trial_rule.h"

namespace {
/// A frame's work changes with the scene: slowly by a third, and by 6% from second to second.
int Play(std::array<double, 3> cost, bool third, unsigned seed, int* seconds = nullptr, bool loading = false) {
    GpuTrial trial{third};
    std::mt19937 rng{seed};
    std::normal_distribution<double> noise{1, 0.06};
    double scene = 1;
    int t = 0, before = trial.Now();
    for (; !trial.Done(); ++t) {
        assert(t < 100000);
        scene = std::clamp(scene * (1 + 0.03 * (noise(rng) - 1) / 0.06), 0.8, 1.35);
        const int way = trial.Now();
        assert(third || way != 2);
        // The counters lag a second behind.
        const double frame = 14 * scene * noise(rng) * (way == before ? cost[way] : (cost[way] + cost[before]) / 2);
        before = way;
        const bool steady = !loading || t % 61 > 12;
        trial.Look(frame * 30, 30, 30 * 100 * noise(rng), steady);
    }
    if (seconds) *seconds = t;
    return trial.Now();
}
} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    int seconds = 0;
    std::array<int, 3> better{}, same{}, worse{}, variant{}, loads{};
    for (unsigned seed = 0; seed < 400; ++seed) {
        ++better[Play({1.10, 1, 1.05}, true, seed, &seconds)];
        ++same[Play({1, 1, 1}, true, seed)];
        ++worse[Play({0.90, 1, 1.02}, true, seed)];
        ++variant[Play({1.08, 1, 0.90}, true, seed)];
        ++loads[Play({1.10, 1, 1.05}, false, seed, nullptr, true)];
    }
    std::printf("%d s; of 400 games: the new way 10%% better: %d %d %d; all the same: %d %d %d; 10%% worse: %d %d %d; its variant 10%% "
                "better: %d %d %d; with loading in between: %d %d\n",
                seconds, better[0], better[1], better[2], same[0], same[1], same[2], worse[0], worse[1], worse[2], variant[0], variant[1],
                variant[2], loads[0], loads[1]);
    assert(seconds == 252);
    assert(better[1] >= 398 && loads[1] >= 398);
    assert(same[1] >= 330);
    assert(worse[0] >= 385);
    assert(variant[2] >= 385);

    GpuTrial nothing{true};
    for (int i = 0; i < 1801; ++i) nothing.Look(0, 0, 0, false);
    assert(nothing.Done() && nothing.Now() == GpuTrial::Usual);
    std::printf("gpu trial: ok\n");
    return 0;
}
