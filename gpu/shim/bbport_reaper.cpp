// SPDX-License-Identifier: GPL-2.0-or-later
// Great-One: see bbport_reaper.h. BB_REAPER=0: everything is freed where it was before, on the caller's thread.
#include "bbport_reaper.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>

#include <pthread.h>

namespace BbReaper {
namespace {
using Clock = std::chrono::steady_clock;

/// Waiting to be freed at most: over it the caller frees what it brings itself.
constexpr std::uint64_t MaxBacklog = 512ull << 20;

struct Entry {
    std::uint64_t bytes;
    std::function<void()> free;
};

struct State {
    std::mutex lock;
    std::condition_variable work; ///< something was pushed
    std::condition_variable done; ///< something was freed
    std::deque<Entry> queue;
    std::uint64_t backlog = 0;                ///< bytes in the queue or being freed
    std::uint64_t pushed = 0, finished = 0;   ///< entries
    bool started = false;
    Totals totals;
    // For the log's line, at most one a minute.
    std::uint64_t freed = 0, freed_bytes = 0;
    double total_ms = 0, longest_ms = 0;
    std::uint64_t longest_bytes = 0;
    Clock::time_point next_line{};
};

/// Never destroyed: the thread runs until the process ends.
State& S() {
    static State* const state = new State;
    return *state;
}

void Loop() {
    pthread_setname_np(pthread_self(), "bb:Reaper");
    State& s = S();
    std::unique_lock lk{s.lock};
    while (true) {
        s.work.wait(lk, [&] { return !s.queue.empty(); });
        Entry entry = std::move(s.queue.front());
        s.queue.pop_front();
        lk.unlock();
        const auto start = Clock::now();
        entry.free();
        entry.free = nullptr;
        const auto end = Clock::now();
        const double ms = std::chrono::duration<double, std::milli>(end - start).count();
        lk.lock();
        ++s.finished;
        s.backlog -= entry.bytes;
        ++s.freed;
        s.freed_bytes += entry.bytes;
        s.total_ms += ms;
        ++s.totals.frees;
        s.totals.bytes += entry.bytes;
        s.totals.ns += std::uint64_t(ms * 1e6);
        if (ms > s.longest_ms) {
            s.longest_ms = ms;
            s.longest_bytes = entry.bytes;
        }
        if (end >= s.next_line) {
            std::printf("Reaper: %llu frees, %llu MiB, in %.1f ms off the drawing thread; the longest %.1f ms (%llu KiB)\n",
                        (unsigned long long)s.freed, (unsigned long long)(s.freed_bytes >> 20), s.total_ms, s.longest_ms,
                        (unsigned long long)(s.longest_bytes >> 10));
            std::fflush(stdout);
            s.freed = s.freed_bytes = s.longest_bytes = 0;
            s.total_ms = s.longest_ms = 0;
            s.next_line = end + std::chrono::seconds(60);
        }
        s.done.notify_all();
    }
}
} // namespace

void Push(std::uint64_t bytes, std::function<void()> free) {
    static const bool on = [] {
        const char* env = std::getenv("BB_REAPER");
        return !(env && env[0] == '0');
    }();
    if (on) {
        State& s = S();
        std::unique_lock lk{s.lock};
        if (s.backlog + bytes <= MaxBacklog) {
            if (!s.started) {
                s.started = true;
                s.next_line = Clock::now() + std::chrono::seconds(60);
                std::thread(Loop).detach();
            }
            s.backlog += bytes;
            ++s.pushed;
            s.queue.push_back({bytes, std::move(free)});
            lk.unlock();
            s.work.notify_one();
            return;
        }
    }
    free();
}

bool Drain() {
    State& s = S();
    std::unique_lock lk{s.lock};
    const std::uint64_t until = s.pushed;
    if (s.finished >= until) {
        return false;
    }
    s.done.wait(lk, [&] { return s.finished >= until; });
    return true;
}

Totals Done() {
    State& s = S();
    std::scoped_lock lk{s.lock};
    return s.totals;
}

} // namespace BbReaper
