// SPDX-License-Identifier: GPL-3.0-or-later
// The steady pace of a hot phone (gpu/shim/bbport_pace_rule.h) on a model of its GPU.
//   clang++ -std=c++20 -UNDEBUG -Igpu/shim tests/test_pace.cpp -o pace-test && ./pace-test
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <random>

#include "bbport_pace_rule.h"

using BbPace::Rule;

namespace {
/// A frame costs `cycles` million GPU cycles; the GPU gives at most `cap` million a second and its governor takes the
/// clock that keeps it about 3/4 busy.
struct Phone {
    double cycles = 13.3, cap = 600;
    std::mt19937 rng{3};
    double fps = 0, busy = 0;
    void Look(unsigned limit) {
        std::normal_distribution<double> scene{1.0, 0.05};
        const double c = cycles * scene(rng);
        fps = std::min<double>(limit, cap / c);
        const double needs = fps * c;
        busy = 100 * needs / std::min(cap, needs / 0.75);
    }
};
struct Run {
    int moves = 0, at_low = 0, looks = 0;
    unsigned last = 0;
    double sum = 0;
};
Run Play(Rule& rule, Phone& phone, unsigned& limit, int looks) {
    Run r;
    for (int i = 0; i < looks; ++i) {
        phone.Look(limit);
        const unsigned to = rule.Step(phone.fps, int(phone.busy));
        r.moves += to != limit;
        limit = to;
        r.at_low += limit == Rule::Low;
        r.sum += phone.fps;
        ++r.looks;
    }
    r.last = limit;
    return r;
}
} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    { // The log of 2026-12-25 (Galaxy S25 Ultra): cool, then hot (320 to 350 million cycles a second), then cool again.
        Rule rule;
        Phone phone;
        unsigned limit = Rule::High;
        Run r = Play(rule, phone, limit, 150);
        assert(r.moves == 0 && r.sum / r.looks > 29.9);
        phone.cap = 335;
        r = Play(rule, phone, limit, 12);
        assert(r.last == Rule::Low); // within 24 s
        r = Play(rule, phone, limit, 300);
        std::printf("hot, 10 min: %d moves, %.1f FPS\n", r.moves, r.sum / r.looks);
        assert(r.moves == 0 && r.sum / r.looks > 23.5);
        phone.cap = 600;
        r = Play(rule, phone, limit, 60);
        assert(r.last == Rule::High && r.moves == 1);
        r = Play(rule, phone, limit, 300);
        assert(r.moves == 0);
    }
    { // A phone that nearly keeps 30 is left alone.
        Rule rule;
        Phone phone;
        unsigned limit = Rule::High;
        phone.cap = 13.3 * 28;
        const Run r = Play(rule, phone, limit, 300);
        std::printf("28 FPS: %d moves, %.1f FPS\n", r.moves, r.sum / r.looks);
        assert(r.last == Rule::High && r.moves == 0);
    }
    { // The CPU is the limit (the GPU half idle), loading, and a phone that hides the load: never.
        Rule rule;
        for (int i = 0; i < 200; ++i) assert(rule.Step(22, 60) == Rule::High);
        for (int i = 0; i < 200; ++i) assert(rule.Step(i % 3 ? 5 : 11, 95) == Rule::High);
        for (int i = 0; i < 200; ++i) assert(rule.Step(20, -1) == Rule::High);
    }
    { // The load hides behind a low clock: 24 looks easy and 30 does not hold. The tries get rarer.
        Rule rule;
        unsigned limit = Rule::High;
        int moves = 0, low = 0;
        for (int i = 0; i < 1800; ++i) { // an hour
            const double fps = limit == Rule::High ? 24.5 : 24;
            const unsigned to = rule.Step(fps, limit == Rule::High ? 95 : 74);
            moves += to != limit, limit = to, low += limit == Rule::Low;
        }
        std::printf("an hour of failed returns: %d moves, %.0f%% of the time at 24\n", moves, low / 18.0);
        assert(moves <= 16 && low > 1550);
    }
    std::printf("pace: ok\n");
    return 0;
}
