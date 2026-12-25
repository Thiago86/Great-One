// SPDX-License-Identifier: GPL-3.0-or-later
// When a phone that gets hot goes over to 20 x 3 frames and back (gpu/shim/bbport_pace_rule.h), on a model of its heat.
//   clang++ -std=c++20 -UNDEBUG -Igpu/shim tests/test_pace.cpp -o pace-test && ./pace-test
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <random>

#include "bbport_pace_rule.h"

using BbPace::Rule;

namespace {
/// 6.4 W at 30 x 2 frames, 4.6 W at 20 x 3 (estimated from the power lines of a Galaxy S25 Ultra); the case gives off `away` W at
/// the temperature where Android calls the heat severe (headroom 1). The GPU does at most `cap` million cycles a second,
/// less and less from a headroom of 0.97 on; 30 x 2 take 444 of them, 20 x 3 take 346.
struct Phone {
    double headroom = 0.78, away = 4.8, others = 0;
    bool tells = true;
    std::mt19937 rng{3};
    Rule::Look Look(bool low) {
        std::normal_distribution<double> scene{1.0, 0.04};
        const double cap = std::clamp(560 - std::max(0.0, headroom - 0.97) * 9000, 160.0, 560.0);
        const double limit = low ? 20 : 30, needs = (low ? 346 : 444) * scene(rng), share = std::min(1.0, cap / needs);
        const double clock = std::min(cap, needs / 0.75);
        const double watts = 0.6 + (low ? 4.0 : 5.8) * share + others;
        // 30 degrees make 1.0 of headroom; the room is at 28 degrees, severe at 43: half of it is heat above the room. The
        // rest is the measured rise: from 0.77 to 0.97 in four minutes.
        headroom += (watts - away * (headroom - 0.5) / 0.5) * 2 / 3600;
        return {.fps = limit * share, .busy = int(100 * needs * share / clock), .headroom = tells ? headroom : NAN,
                .status = !tells ? 0 : headroom >= 1 ? 3 : headroom >= 0.89 ? 2 : headroom >= 0.82 ? 1 : 0};
    }
};
struct Run {
    int moves = 0, low = 0, looks = 0, short_looks = 0, first = -1;
    double shown = 0, peak = 0;
};
Run Play(Rule& rule, Phone& phone, int looks) {
    Run r;
    for (int i = 0; i < looks; ++i) {
        const bool before = rule.Low();
        const auto look = phone.Look(before);
        const bool now = rule.Step(look);
        r.moves += now != before;
        if (now && r.first < 0) r.first = i;
        r.low += now;
        r.short_looks += look.fps * (before ? 3 : 2) < 55;
        r.shown += look.fps * (before ? 3 : 2);
        r.peak = std::max(r.peak, phone.headroom);
        ++r.looks;
    }
    r.shown /= r.looks;
    return r;
}
void Say(const char* what, const Run& r) {
    std::printf("%-34s %5.1f min: over after %5.1f min, %2d changes, %3.0f%% of the time at 20 x 3, %4.1f shown, below 55 for %4.1f%%, headroom up to %.2f\n",
                what, r.looks / 30.0, r.first / 30.0, r.moves, 100.0 * r.low / r.looks, r.shown, 100.0 * r.short_looks / r.looks, r.peak);
}
} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    { // half an hour without a cooler, against the same phone without the rule
        Rule rule;
        Phone phone;
        const Run r = Play(rule, phone, 900);
        Say("30 minutes, no cooler", r);
        Phone plain;
        int below = 0;
        double shown = 0;
        for (int i = 0; i < 900; ++i) {
            const auto look = plain.Look(false);
            below += look.fps * 2 < 55;
            shown += look.fps * 2;
        }
        std::printf("%-34s %5.1f min: %4.1f shown, below 55 for %4.1f%%\n", "without the rule", 30.0, shown / 900, below / 9.0);
        assert(r.first > 60);              // not in the first two minutes of a cool phone
        assert(r.shown > 59 && r.short_looks < 20);
        assert(r.peak < 1.02);
        assert(r.moves <= 20);             // no going to and fro
        assert(below > 300);
    }
    { // a cooler: never
        Rule rule;
        Phone phone{.away = 9};
        const Run r = Play(rule, phone, 900);
        Say("with a cooler", r);
        assert(r.moves == 0);
    }
    { // it starts hot
        Rule rule;
        Phone phone{.headroom = 0.97};
        const Run r = Play(rule, phone, 300);
        Say("starts hot", r);
        assert(r.first >= 0 && r.first < 10);
    }
    { // something else takes 3 W: no rule helps, and it does not flutter
        Rule rule;
        Phone phone{.others = 3};
        const Run r = Play(rule, phone, 900);
        Say("3 W for something else", r);
        assert(r.moves <= 6);
    }
    { // a phone that keeps its headroom to itself: the frame rate tells
        Rule rule;
        Phone phone{.tells = false};
        const Run r = Play(rule, phone, 900);
        Say("no headroom readings", r);
        assert(r.moves >= 1 && r.moves <= 20);
    }
    { // loading, menus: nothing is judged
        Rule rule;
        for (int i = 0; i < 200; ++i) assert(!rule.Step({.fps = 3, .busy = 99, .headroom = 1.02, .status = 3}));
        for (int i = 0; i < 4; ++i) assert(!rule.Step({.fps = 30, .busy = 80, .headroom = 0.97, .status = 2}));
        assert(rule.Step({.fps = 30, .busy = 80, .headroom = 0.97, .status = 2}));
        // Not back before 90 s, however cool.
        for (int i = 0; i < 44; ++i) assert(rule.Step({.fps = 20, .busy = 50, .headroom = 0.7, .status = 0}));
        assert(!rule.Step({.fps = 20, .busy = 50, .headroom = 0.7, .status = 0}));
    }
    std::printf("pace: ok\n");
    return 0;
}
