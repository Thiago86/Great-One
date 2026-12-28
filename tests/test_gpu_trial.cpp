// SPDX-License-Identifier: GPL-3.0-or-later
// The trial of the ways to record a frame (gpu/shim/bbport_gpu_trial_rule.h) on made-up games.
//   clang++ -std=c++20 -UNDEBUG -Igpu/shim tests/test_gpu_trial.cpp -o gpu-trial-test && ./gpu-trial-test
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <deque>
#include <random>

#include "bbport_gpu_trial_rule.h"

namespace {
struct Game {
    std::array<double, 3> cost;
    bool third = true, loading = false;
    int late = 4;          ///< frames between the recording of a frame and its time
    int usual_first = 0;   ///< frames recorded with the usual way before any other
    int frames = 0;
    std::array<int, 3> recorded{};
    GpuTrial trial{true};

    Game(std::array<double, 3> cost_, bool third_, bool loading_ = false) : cost{cost_}, third{third_}, loading{loading_}, trial{third_} {}
    /// A frame's work changes with the scene: slowly by a third, by 5% from frame to frame, and some take twice as long.
    int Play(unsigned seed) {
        std::mt19937 rng{seed};
        std::normal_distribution<double> noise{1, 0.05};
        std::uniform_real_distribution<double> chance{0, 1};
        std::deque<std::array<double, 3>> pipe;
        double scene = 1;
        bool other = false;
        for (; !trial.Done(); ++frames) {
            assert(frames < 100000);
            scene = std::clamp(scene * (1 + 0.01 * (noise(rng) - 1) / 0.05), 0.75, 1.35);
            const int way = trial.Now();
            assert(third || way != 2);
            ++recorded[way];
            other |= way != GpuTrial::Usual;
            usual_first += !other;
            const bool load = loading && frames % 1900 > 1500;
            const bool changes = chance(rng) < 0.02; // the way changed in the middle of the frame
            const double gpu = load ? 1.5 : 28 * scene * noise(rng) * cost[way] * (chance(rng) < 0.02 ? 2 : 1);
            pipe.push_back({changes ? 255.0 : double(way), gpu, 95 * scene * noise(rng) * (chance(rng) < 0.03 ? 1.6 : 1)});
            if (int(pipe.size()) > late) {
                trial.Frame(int(pipe.front()[0]), pipe.front()[1], pipe.front()[2]);
                pipe.pop_front();
            }
        }
        return trial.Now();
    }
};
} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::array<int, 3> better{}, same{}, worse{}, variant{}, loads{};
    int longest = 0;
    double error = 0;
    for (unsigned seed = 0; seed < 400; ++seed) {
        Game a{{1.05, 1, 1.05}, true};
        ++better[a.Play(seed)];
        longest = std::max(longest, a.frames);
        error = std::max(error, std::abs(a.trial.Change(0) - 0.7 * std::log(1.05)));
        assert(a.usual_first >= 600);
        ++same[Game{{1, 1, 1}, true}.Play(seed)];
        ++worse[Game{{0.94, 1, 1.02}, true}.Play(seed)];
        ++variant[Game{{1.05, 1, 0.92}, true}.Play(seed)];
        ++loads[Game{{1.05, 1, 1.05}, false, true}.Play(seed)];
    }
    std::printf("%.0f s at 30 FPS at most; of 400 games: the new way 5%% better: %d %d %d; all the same: %d %d %d; 6%% worse: %d %d %d; its "
                "variant 8%% better: %d %d %d; with loading in between: %d %d; a change is off by %.3f at most\n",
                longest / 30.0, better[0], better[1], better[2], same[0], same[1], same[2], worse[0], worse[1], worse[2], variant[0],
                variant[1], variant[2], loads[0], loads[1], error);
    assert(longest < 30 * 100);
    assert(better[1] == 400 && loads[1] == 400);
    assert(same[1] >= 385);
    assert(worse[0] >= 390);
    assert(variant[2] >= 390);
    assert(error < 0.03);

    // No times at all, or a menu for ever: the usual way, and it ends when told to.
    GpuTrial nothing{true};
    for (int i = 0; i < 5000; ++i) {
        nothing.Frame(1, 0.4, 20);
        assert(!nothing.Done() && nothing.Now() == GpuTrial::Usual);
    }
    nothing.Stop();
    assert(nothing.Done() && nothing.Now() == GpuTrial::Usual);
    std::printf("gpu trial: ok\n");
    return 0;
}
