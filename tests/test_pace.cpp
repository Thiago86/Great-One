// SPDX-License-Identifier: GPL-3.0-or-later
// How many frames of its own the game makes on a phone that gets hot (gpu/shim/bbport_pace_rule.h), on a model of its heat.
//   clang++ -std=c++20 -UNDEBUG -Igpu/shim tests/test_pace.cpp -o pace-test && ./pace-test
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <random>

#include "bbport_pace_rule.h"

using BbPace::Rule;

namespace {
/// 6.4 W at 30 frames of the game's own and 30 generated ones a second, 4.6 W at 20 and 40 (estimated from the power lines of a
/// Galaxy S25 Ultra); the case gives off `away` W at the temperature where Android calls the heat severe (headroom 1). The GPU
/// does at most 560 million cycles a second, and 200 from a headroom of 1 until it is down to 0.975; a frame of the game takes 12.3, a generated one 2.5.
struct Phone {
    double headroom = 0.78, away = 5.2, others = 0;
    bool tells = true, severe = false;
    std::mt19937 rng{3};
    Rule::Look Look(double limit) {
        std::normal_distribution<double> scene{1.0, 0.04};
        severe = headroom >= 1 || (severe && headroom > 0.975);
        const double cap = severe ? 200 : 560;
        const double needs = (12.3 * limit + 2.5 * (60 - limit)) * scene(rng), share = std::min(1.0, cap / needs);
        const double watts = 0.6 + (0.4 + 0.18 * limit) * share + others;
        // 30 degrees make 1.0 of headroom; the room is at 28 degrees, severe at 43: half of it is heat above the room. The
        // rest is the measured rise: from 0.77 to 0.97 in four minutes.
        headroom += (watts - away * (headroom - 0.5) / 0.5) * 2 / 3600;
        const double told = std::round(headroom * 100) / 100; // as Android gives it
        return {.fps = limit * share, .headroom = tells ? told : NAN, .status = severe ? 3 : headroom >= 0.89 ? 2 : headroom >= 0.82 ? 1 : 0};
    }
};
struct Run {
    double real = 0, limit = 0, peak = 0, last = 0, least = 100;
    int looks = 0, short_looks = 0, turns = 0;
};
/// `rule` null: the game keeps its 30.
Run Play(Rule* rule, Phone& phone, int looks) {
    Run r;
    double limit = rule ? rule->Limit() : 30, way = 0;
    for (int i = 0; i < looks; ++i) {
        const auto look = phone.Look(limit);
        const double before = limit;
        if (rule) limit = rule->Step(look);
        assert(limit >= Rule::Least && limit <= Rule::Usual && std::abs(limit - before) <= 1.51);
        if (limit != before) {
            r.turns += way != 0 && (limit > before) != (way > 0);
            way = limit - before;
        }
        r.real += look.fps, r.limit += limit;
        r.short_looks += look.fps < before - 1.5; // the GPU could not make them
        r.peak = std::max(r.peak, phone.headroom), r.least = std::min(r.least, limit);
        ++r.looks;
    }
    r.real /= r.looks, r.limit /= r.looks, r.last = limit;
    return r;
}
void Say(const char* what, const Run& r) {
    std::printf("%-44s %3.0f min: %4.1f frames of the game's own (limit %4.1f, least %4.1f, at the end %4.1f, %d turns), too slow for "
                "%4.1f%% of the time, headroom up to %.2f\n",
                what, r.looks / 30.0, r.real, r.limit, r.least, r.last, r.turns, 100.0 * r.short_looks / r.looks, r.peak);
}
} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    // Without a cooler: at 30 the clocks go down and the game with them; with the rule it finds what the phone can give off.
    {
        Phone a, b;
        const Run before = Play(nullptr, a, 30 * 60);
        Say("no cooler, always 30", before);
        Rule rule;
        const Run now = Play(&rule, b, 30 * 60);
        Say("no cooler", now);
        assert(before.short_looks > before.looks / 5);
        assert(now.short_looks < now.looks / 50 && now.peak < 0.99 && now.real > 22 && now.least > 21);
        // It settles instead of going up and down.
        Rule same = rule;
        const Run later = Play(&same, b, 30 * 30);
        Say("  half an hour more", later);
        assert(later.limit > 21 && later.limit < 29 && later.turns < 200);
    }
    // A cooler, or a cold room: 30 all the time.
    {
        Phone phone;
        phone.away = 9;
        Rule rule;
        const Run r = Play(&rule, phone, 30 * 60);
        Say("with a cooler", r);
        assert(r.limit > 29.99 && r.short_looks < r.looks / 50);
    }
    // Something else warms the phone too: 20 at the least, whatever happens.
    {
        Phone phone;
        phone.others = 3;
        Rule rule;
        const Run r = Play(&rule, phone, 30 * 30);
        Say("3 W from elsewhere", r);
        assert(r.least == 20);
        // It stops, and a cooler goes on: back to 30 within some minutes.
        phone.others = 0;
        phone.away = 9;
        Say("  then a cooler", Play(&rule, phone, 30 * 15));
        assert(rule.Limit() == 30);
    }
    // A phone that starts hot (the last log of version 15: 0.89 at the title screen).
    {
        Phone phone;
        phone.headroom = 0.95;
        Rule rule;
        const Run r = Play(&rule, phone, 30 * 30);
        Say("hot at the start", r);
        assert(r.peak < 0.99 && r.short_looks < r.looks / 50);
    }
    // No headroom on the phone, only the status.
    {
        Phone phone;
        phone.tells = false;
        Rule rule;
        const Run r = Play(&rule, phone, 30 * 60);
        Say("only the status", r);
        assert(r.short_looks < r.looks / 6);
    }
    // Loading and menus change nothing.
    Rule rule;
    for (int i = 0; i < 100; ++i) assert(rule.Step({.fps = 3, .headroom = 1.2, .status = 3}) == 30);
    assert(rule.Step({.fps = 30, .headroom = NAN, .status = 1}) == 30);
    std::printf("pace: ok\n");
    return 0;
}
