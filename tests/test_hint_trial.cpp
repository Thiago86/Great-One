// SPDX-License-Identifier: GPL-3.0-or-later
// The trial of the performance hint session's ways (gpu/shim/bbport_hint_trial.h) on made-up phones.
//   clang++ -std=c++20 -UNDEBUG -Igpu/shim tests/test_hint_trial.cpp -o hint-trial-test && ./hint-trial-test
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <random>

#include "bbport_hint_trial.h"

namespace {
/// Mean clock and frame rate of each way; the scene moves both for all of them.
int Play(std::array<double, 3> clock, std::array<double, 3> fps, bool offered, unsigned seed, int* used = nullptr, bool loads = false) {
    HintTrial trial{offered};
    std::mt19937 rng{seed};
    std::normal_distribution<double> noise{0, 0.12}, hitch{-0.2, 0.2};
    int looks = 0;
    while (!trial.Done()) {
        const double scene = 1 + 0.12 * std::sin(looks / 23.0);
        const int w = trial.Now();
        assert(offered || w != 1);
        const bool loading = loads && looks % 97 > 80;
        trial.Look(loading ? 4 : std::min(30.0, fps[w] + hitch(rng)), 30, clock[w] * scene + noise(rng));
        ++looks;
        assert(looks < 5000);
    }
    if (used) *used = looks;
    std::printf("%.2f/%.2f/%.2f GHz, %.1f/%.1f/%.1f FPS: way %d after %d looks (%d, %d, %d counted)\n", trial.Clock(0), trial.Clock(1),
                trial.Clock(2), trial.Fps(0), trial.Fps(1), trial.Fps(2), trial.Best(), looks, trial.Looks(0), trial.Looks(1), trial.Looks(2));
    return trial.Best();
}
} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    int looks = 0, wrong = 0;
    for (unsigned seed = 0; seed < 20; ++seed) {
        wrong += Play({2.5, 2.1, 2.45}, {30, 30, 30}, true, seed, &looks) != 1; // efficiency helps
        wrong += Play({2.5, 2.5, 2.1}, {30, 30, 30}, true, seed) != 2;          // no session is better
        wrong += Play({2.5, 2.5, 2.5}, {30, 30, 30}, true, seed) != 0;          // all the same: as it was
    }
    std::printf("%d of 60 wrong\n", wrong);
    assert(wrong <= 2);
    assert(looks == 120); // 4 minutes
    assert(Play({2.5, 1.6, 2.5}, {30, 24, 30}, true, 1) == 0); // lower clocks, but frames lost
    assert(Play({2.5, 0, 2.0}, {30, 0, 30}, false, 1) == 2);   // an Android without the preference
    assert(Play({2.5, 2.1, 2.5}, {30, 30, 30}, true, 5, &looks, true) == 1); // loading in between
    std::printf("hint trial: ok\n");
    return 0;
}
