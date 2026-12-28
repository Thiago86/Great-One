// The thread that gives GPU memory back (gpu/shim/bbport_reaper.cpp):
//   clang++ -std=c++20 -UNDEBUG -Igpu/shim tests/test_reaper.cpp gpu/shim/bbport_reaper.cpp -lpthread -o reaper-test && ./reaper-test
// (and with -fsanitize=thread; BB_REAPER=0 ./reaper-test: everything on the caller's thread)
#include "bbport_reaper.h"

#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

int main() {
    const char* env = std::getenv("BB_REAPER");
    const bool off = env && env[0] == '0';
    const auto here = std::this_thread::get_id();
    assert(!BbReaper::Drain()); // nothing yet

    // In the order of the calls, all of them done after Drain, not on this thread.
    std::vector<int> order; // only the reaper's thread writes it, this one reads after Drain
    std::atomic<bool> elsewhere{true};
    for (int i = 0; i < 1000; ++i) {
        BbReaper::Push(1 << 10, [&, i] {
            order.push_back(i);
            elsewhere = elsewhere && std::this_thread::get_id() != here;
            if (i == 0) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        });
    }
    const bool waited = BbReaper::Drain();
    assert(waited != off && order.size() == 1000);
    for (int i = 0; i < 1000; ++i) assert(order[std::size_t(i)] == i);
    assert(elsewhere != off);
    assert(!BbReaper::Drain());

    // Over 512 MiB waiting the caller frees what it brings itself: it cannot run away from the reaper.
    std::atomic<int> freed{0}, by_caller{0};
    for (int i = 0; i < 40; ++i) {
        BbReaper::Push(64ull << 20, [&] {
            if (std::this_thread::get_id() == here) ++by_caller;
            else std::this_thread::sleep_for(std::chrono::milliseconds(2));
            ++freed;
        });
    }
    BbReaper::Drain();
    assert(freed == 40 && by_caller >= (off ? 40 : 8));

    // From several threads at once, with others waiting for what they pushed.
    std::atomic<int> count{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&] {
            for (int i = 0; i < 500; ++i) {
                std::atomic<bool> mine{false};
                BbReaper::Push(4096, [&] { mine = true, ++count; });
                BbReaper::Drain();
                assert(mine);
            }
        });
    }
    for (auto& thread : threads) thread.join();
    assert(count == 2000);
    const auto totals = BbReaper::Done();
    assert(off ? totals.frees == 0 : totals.frees >= 3000 && totals.bytes >= 512ull << 20 && totals.ns > 0);
    std::printf("reaper: ok (%llu frees on its thread)\n", static_cast<unsigned long long>(totals.frees));
    return 0;
}
