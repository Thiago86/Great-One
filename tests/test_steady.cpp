// SPDX-License-Identifier: GPL-3.0-or-later
// How many frames the screen gets for each of the game's (gpu/shim/bbport_steady_rule.h), on a model of the way there: the
// GPU draws the game's frames and makes the generated ones, one after the other; the app shows one frame a refresh.
//   clang++ -std=c++20 -UNDEBUG -Igpu/shim tests/test_steady.cpp -o steady-test && ./steady-test
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <random>
#include <vector>

#include "bbport_steady_rule.h"

using BbSteady::Rule;

namespace {
struct Case {
    double gpu = 28, jitter = 0.05, spikes = 0.01; ///< ms for a frame of the game; how it varies; how many take 5 to 25 ms more
    double limit = 30, hz = 60, refresh = 0;       ///< the display's rate, and the refresh the rule is told (0: 60 frames a second)
    unsigned usual = 2, most = 4;
    bool steady = true, tells = true;              ///< the rule; the app says what was shown
    double silent_from = 1e18, silent_to = 1e18;   ///< the app is away: nothing shown (ms)
    double heavy_from = 1e18, heavy = 0;           ///< from then on so many ms more
    int seconds = 120;
};
struct Result {
    double shown = 0, real = 0, delay = 0, extra = 0;
    int worst = 1000, waits = 0; ///< the second with the fewest new frames; refreshes without one
    double refresh = 0;
    int spaced = 0;              ///< frames of the game that were not planned
};

Result Play(const Case& c, unsigned seed) {
    std::mt19937 rng{seed};
    std::normal_distribution<double> normal{0, 1};
    std::uniform_real_distribution<double> uniform{0, 1};
    const double period = 1000 / c.hz;
    Rule rule;
    rule.Use({.refresh = c.refresh ? c.refresh : 1000.0 / 60, .usual = c.usual, .most = c.most});
    struct Frame {
        double ready;
        std::uint64_t number;
        double started; ///< of the real frame, else 0
    };
    std::deque<Frame> queue;
    std::vector<std::pair<std::uint64_t, double>> told;
    std::deque<std::pair<double, double>> open; ///< Next's time, first frame's ready time
    std::vector<double> latches;
    double tick = uniform(rng) * period, scene = 0, now = 0, drawn = 0, free = 0, slot = 0, usual_interval = 1000 / c.limit;
    std::uint64_t number = 0;
    Result r;
    int count = 0;
    double delays = 0;
    int delayed = 0;
    const auto display = [&](double until) {
        for (; tick <= until; tick += period) {
            const bool away = tick >= c.silent_from && tick < c.silent_to;
            if (away) {
                queue.clear();
                continue;
            }
            if (!queue.empty() && queue.front().ready <= tick - 1) {
                const Frame f = queue.front();
                queue.pop_front();
                latches.push_back(tick);
                told.emplace_back(f.number, tick + 0.3 * std::abs(normal(rng)));
                if (f.started) {
                    delays += tick - f.started;
                    ++delayed;
                }
            }
        }
    };
    while (now < c.seconds * 1000.0) {
        // The next frame of the game: the limit, the GPU done with the one before the last, and the processor.
        now = std::max({now + 16, slot, drawn});
        scene = std::clamp(scene * 0.98 + 0.02 * normal(rng), -0.2, 0.2);
        double gpu = c.gpu * (1 + scene * 0.5) * (1 + c.jitter * normal(rng)) + (now > c.heavy_from ? c.heavy : 0);
        gpu += uniform(rng) < c.spikes ? 5 + 20 * uniform(rng) : 0;
        display(now - 1);
        for (auto& [n, at] : told) {
            if (c.tells) rule.Shown(n, at);
        }
        told.clear();
        while (!open.empty() && open.front().second <= now) {
            rule.Ready(open.front().first, open.front().second);
            open.pop_front();
        }
        const bool follows = c.steady && rule.Follows(now);
        const unsigned frames = c.steady ? rule.Next(now) : c.usual;
        assert(frames >= c.usual && frames <= c.most);
        assert(follows || frames == c.usual);
        r.spaced += !follows;
        r.extra += frames - c.usual;
        const double start = std::max(now, free), done = start + std::max(5.0, gpu - 4); // some of it is drawn already
        drawn = done;
        double at = done + 2.4;
        const double first = at + 2.2;
        for (unsigned i = 0; i + 1 < frames; ++i) {
            at += 2.2;
            // Not planned: spaced by the average, as before.
            queue.push_back({follows ? at + 0.3 : std::max(at + 0.3, now + usual_interval / frames * i), ++number, 0});
        }
        queue.push_back({follows ? at + 0.6 : std::max(at + 0.6, now + usual_interval * (frames - 1) / frames), ++number, now});
        free = at + 0.6;
        rule.Handed(number);
        open.emplace_back(now, first + 0.3);
        slot = std::max(slot, now) + (follows ? rule.Period(1000 / c.limit) : 1000 / c.limit);
        ++count;
    }
    std::vector<int> per(std::size_t(c.seconds), 0);
    for (std::size_t i = 0; i < latches.size(); ++i) {
        if (latches[i] >= 3000 && latches[i] < c.seconds * 1000.0) {
            ++per[std::size_t(latches[i] / 1000)];
            r.shown += 1.0 / (c.seconds - 3);
            if (i) r.waits += int(std::round((latches[i] - latches[i - 1]) / (c.refresh ? c.refresh : 1000.0 / 60))) - 1;
        }
    }
    for (int s = 3; s < c.seconds; ++s) {
        if (s * 1000.0 < c.silent_from - 1000 || s * 1000.0 > c.silent_to + 1000) r.worst = std::min(r.worst, per[std::size_t(s)]);
    }
    r.real = count / double(c.seconds);
    r.extra /= c.seconds;
    r.delay = delays / std::max(1, delayed);
    r.refresh = rule.Refresh();
    return r;
}
Result Say(const char* what, Case c) {
    Result sum;
    for (unsigned seed = 1; seed <= 5; ++seed) {
        const Result r = Play(c, seed);
        sum.shown += r.shown / 5, sum.real += r.real / 5, sum.delay += r.delay / 5, sum.extra += r.extra / 5, sum.refresh = r.refresh;
        sum.waits += r.waits, sum.worst = std::min(sum.worst, r.worst), sum.spaced += r.spaced;
    }
    std::printf("%-34s %5.1f new frames a second, %2d in the worst one, %5d refreshes without in 10 minutes; %4.1f of the game's own, %4.1f a "
                "second with one more; %3.0f ms to the screen\n",
                what, sum.shown, sum.worst, sum.waits, sum.real, sum.extra, sum.delay);
    return sum;
}
} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    // A GPU just short of 30 frames a second: what the logs of a Galaxy S25 Ultra at 443 MHz show, and a little of everything.
    for (const double gpu : {20.0, 26.0, 30.0, 32.0, 36.0, 44.0}) {
        char name[64];
        std::snprintf(name, sizeof(name), "GPU %.0f ms, two frames for each", gpu);
        const Result before = Say(name, {.gpu = gpu, .steady = false});
        std::snprintf(name, sizeof(name), "GPU %.0f ms, steady", gpu);
        const Result now = Say(name, {.gpu = gpu});
        assert(now.shown > 59.6 && now.worst >= 56);
        assert(now.waits * 2 < before.waits || before.waits < 60);
        assert(now.real > before.real * 0.94);
        if (gpu == 20) assert(now.extra < 0.2 && now.waits <= 80);
        if (gpu == 36) assert(before.shown < 56 && before.worst < 52);
    }
    // Rough: every frame another time, many far too late.
    Result r = Say("varying by 12%, spikes", {.gpu = 28, .jitter = 0.12, .spikes = 0.04});
    assert(r.shown > 59.3);
    // Held to fewer frames by the heat: the screen has its 60 all the same.
    for (const double limit : {27.0, 24.0, 20.0}) {
        r = Say("held by the heat", {.gpu = 26, .limit = limit});
        assert(r.shown > 59.8 && std::abs(r.real - limit) < 0.7);
    }
    // Suddenly a heavy view.
    r = Say("8 ms more from one frame to the next", {.gpu = 24, .heavy_from = 60000, .heavy = 8});
    assert(r.shown > 59.6);
    // The display's own clock is a little off: the rule takes its measure, and the game follows it.
    for (const double hz : {59.7, 60.3}) {
        r = Say("another clock", {.gpu = 20, .hz = hz});
        assert(std::abs(r.shown - hz) < 0.15 && std::abs(r.refresh - 1000 / hz) < 0.05);
    }
    // x3 at 20 and x4 at 30, on 60 and 120 Hz.
    r = Say("three for each at 20", {.gpu = 40, .limit = 20, .usual = 3});
    assert(r.shown > 59.5);
    r = Say("120 Hz, four for each", {.gpu = 18, .jitter = 0.03, .spikes = 0, .hz = 120, .refresh = 1000.0 / 120, .usual = 4});
    assert(r.shown > 115 && r.extra == 0);
    // An app that does not tell, and a display with another rhythm: spaced as before, and never more frames than usual.
    r = Say("the app does not tell", {.gpu = 32, .tells = false});
    assert(r.extra == 0);
    r = Say("90 Hz, meant for 60", {.gpu = 20, .hz = 90});
    assert(r.extra < 3);
    // The screen is off for a while: it finds its way back.
    r = Say("away for 20 s", {.gpu = 32, .silent_from = 40000, .silent_to = 60000});
    assert(r.worst >= 50 && r.spaced < 5 * 1200);

    Rule rule;
    assert(!rule.Follows(0) && rule.Next(5) == 2 && rule.Period(33.3) == 33.3);
    for (std::uint64_t i = 1; i < 20; ++i) rule.Shown(i, 1000 + double(i) * 1000 / 60);
    rule.Handed(21);
    assert(rule.Follows(1330) && rule.Next(1330) >= 2);
    assert(rule.Period(33.3) > 29.9 && rule.Period(33.3) < 34.7);
    assert(!rule.Follows(1800)); // silence
    // Fences complete before the frame was even started, with times from long ago: as if they were complete at once.
    for (int i = 0; i < 100; ++i) rule.Ready(2000 + 33.0 * i, i % 2 ? 5 : 0);
    assert(rule.Delay() < 0.01 && std::abs(rule.FrameTime() - 33) < 0.01);
    rule.Restart();
    assert(!rule.Follows(1330) && rule.Next(1330) == 2);
    std::printf("steady: ok\n");
    return 0;
}
