// SPDX-License-Identifier: GPL-3.0-or-later
// The CPU's clock ceiling (gpu/shim/bbport_clock_cap_rule.h) on a model of the phone.
//   clang++ -std=c++20 -UNDEBUG -Igpu/shim tests/test_clock_cap.cpp -o clock-cap-test && ./clock-cap-test
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <random>

#include "bbport_clock_cap_rule.h"

using BbClockCap::Rule;

namespace {
/// The game: a frame needs `cpu` million cycles one after another and `gpu` ms, and waits for the limit.
struct Phone {
    double limit = 30, cpu = 40, gpu = 20, free_clock = 2400;
    std::mt19937 rng{7};
    double Fps(int ceiling) {
        const double clock = ceiling ? std::min<double>(ceiling, free_clock) : free_clock;
        const double ms = std::max({1000 / limit, cpu * 1000 / clock, gpu});
        std::normal_distribution<double> noise{-0.4, 0.25}; // hitches
        return std::min(limit, 1000 / ms + noise(rng));
    }
    int Busy(double fps) const { return int(std::min(100.0, gpu * fps / 10)); }
};

struct Run {
    int last = 0, moves = 0, looks_at_limit = 0, looks = 0;
    double sum = 0;
};
Run Play(Rule& rule, Phone& phone, int looks) {
    Run r;
    int ceiling = 0;
    static int current = 0;
    ceiling = current;
    for (int i = 0; i < looks; ++i) {
        const double fps = phone.Fps(ceiling);
        const int to = rule.Step(fps, phone.Busy(fps));
        r.moves += to != ceiling;
        ceiling = to;
        r.sum += ceiling ? ceiling : phone.free_clock;
        r.looks_at_limit += fps >= phone.limit - 1.5;
        ++r.looks;
    }
    r.last = current = ceiling;
    return r;
}
} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    Rule rule{30};
    Phone phone;
    // Ten seconds at the limit before the ceiling comes, then lower where nothing is lost: 40 M cycles in
    // 33 ms need 1.2 GHz.
    assert(Play(rule, phone, 4).last == 0);
    assert(Play(rule, phone, 1).last == 2000);
    Run r = Play(rule, phone, 60);
    std::printf("light scene: %d MHz, %d moves, %d of %d looks at the limit\n", r.last, r.moves, r.looks_at_limit, r.looks);
    assert(r.last == 1600 && r.moves == 2 && r.looks_at_limit >= r.looks - 1);
    // A heavier place: 62 M cycles need 1.86 GHz. The ceiling goes up until the frames are back and stays there.
    phone.cpu = 62;
    r = Play(rule, phone, 60);
    std::printf("heavy scene: %d MHz, %d moves, %d of %d looks at the limit\n", r.last, r.moves, r.looks_at_limit, r.looks);
    assert(r.last == 2000);
    r = Play(rule, phone, 120);
    std::printf("heavy scene, 4 minutes: %d MHz, %d moves, %d of %d looks at the limit\n", r.last, r.moves, r.looks_at_limit, r.looks);
    assert(r.last == 2000 && r.looks_at_limit > r.looks * 85 / 100);
    // The hot phone: the GPU takes 50 ms. A faster CPU gives nothing: the ceiling does not go up.
    phone.cpu = 45, phone.gpu = 50;
    r = Play(rule, phone, 60);
    std::printf("GPU at its limit: %d MHz, %d moves\n", r.last, r.moves);
    assert(r.last != 0 && r.last <= 2000);
    // Loading lifts it at once, play brings it back.
    phone.gpu = 1, phone.cpu = 200;
    assert(Play(rule, phone, 1).last == 0);
    phone.gpu = 20, phone.cpu = 40;
    assert(Play(rule, phone, 6).last != 0);
    // 24 FPS: the same rule on its own limit.
    {
        Rule at24{24};
        int ceiling = 0;
        Phone slow;
        slow.limit = 24, slow.cpu = 50;
        for (int i = 0; i < 80; ++i) {
            const double fps = slow.Fps(ceiling);
            ceiling = at24.Step(fps, slow.Busy(fps));
        }
        std::printf("24 FPS: %d MHz\n", ceiling);
        assert(ceiling == 1600);
    }
    // A scene that changes all the time: the ceiling may move, the frames must not suffer.
    {
        Rule walk{30};
        Phone p;
        std::mt19937 g{3};
        int ceiling = 0, bad = 0, moves = 0;
        double clock = 0;
        for (int i = 0; i < 900; ++i) { // half an hour
            if (i % 12 == 0) p.cpu = 32 + int(g() % 30), p.gpu = 14 + int(g() % 16);
            const double fps = p.Fps(ceiling);
            const double free = std::min(30.0, 1000 / std::max({1000 / 30.0, p.cpu * 1000 / p.free_clock, p.gpu}));
            bad += fps < free - 2.5;
            const int to = walk.Step(fps, p.Busy(fps));
            moves += to != ceiling;
            ceiling = to;
            clock += ceiling ? ceiling : p.free_clock;
        }
        std::printf("half an hour of changing scenes: %.0f MHz on average, %d moves, %d of 900 looks lost frames to the ceiling\n", clock / 900, moves, bad);
        assert(bad < 90);
    }
    std::puts("clock ceiling: ok");
}
