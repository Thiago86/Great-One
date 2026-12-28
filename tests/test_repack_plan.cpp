// Which free slots the arena repack gives to the copies it moves (gpu/shim/bbport_repack_plan.h):
//   clang++ -std=c++20 -UNDEBUG -Igpu/shim tests/test_repack_plan.cpp -o repack-plan-test && ./repack-plan-test
#include "bbport_repack_plan.h"

#include <cassert>
#include <cstdio>
#include <functional>
#include <map>
#include <random>
#include <set>

using namespace BbRepack;
constexpr std::uint64_t Block = 16384;

/// Every block at most once, in a free slot of its own, the list of free slots without them; how many got one.
static std::uint64_t Check(const std::vector<std::uint64_t>& blocks, std::vector<std::uint64_t> free, std::size_t most) {
    const std::set<std::uint64_t> before(free.begin(), free.end());
    const auto runs = Plan(blocks, free, Block, most);
    assert(runs.size() <= most);
    std::set<std::uint64_t> taken, placed;
    std::uint64_t last_first = 0;
    for (const Run& run : runs) {
        assert(run.count != 0 && run.first >= last_first && run.first + run.count <= blocks.size());
        last_first = run.first;
        for (std::uint64_t i = 0; i < run.count; ++i) {
            assert(blocks[run.first + i] == run.block + i);
            assert(placed.insert(run.block + i).second);
            assert(before.contains(run.slot + i * Block) && taken.insert(run.slot + i * Block).second);
        }
    }
    assert(std::is_sorted(free.begin(), free.end(), std::greater<>{}));
    const std::set<std::uint64_t> left(free.begin(), free.end());
    assert(left.size() == free.size() && left.size() + taken.size() == before.size());
    for (const std::uint64_t slot : left) {
        assert(before.contains(slot) && !taken.contains(slot));
    }
    if (runs.size() < most) {
        assert(placed.size() == std::min<std::size_t>(blocks.size(), before.size())); // nothing left undone
    }
    return placed.size();
}

int main() {
    // A run of blocks goes into the smallest hole that holds all of it: one bind.
    std::vector<std::uint64_t> free;
    for (const std::uint64_t slot : {0, 1, 2, 3, 4, 5, 6, 7, 20, 21, 22, 23, 40}) free.push_back(slot * Block);
    auto runs = Plan(std::vector<std::uint64_t>{100, 101, 102, 103}, free, Block, 48);
    assert(runs.size() == 1 && runs[0].block == 100 && runs[0].slot == 20 * Block && runs[0].count == 4 && free.size() == 9);
    // None is large enough: the largest first.
    runs = Plan(std::vector<std::uint64_t>{200, 201, 202, 203, 204, 205, 206, 207, 208, 300}, free, Block, 48);
    assert(runs.size() == 2 && runs[0].count == 8 && runs[0].slot == 0 && runs[1].slot == 40 * Block && free.empty());
    // The most runs: the long ones go first.
    for (const std::uint64_t slot : {0, 2, 4, 5, 6}) free.push_back(slot * Block);
    runs = Plan(std::vector<std::uint64_t>{1, 3, 5, 6, 7}, free, Block, 1);
    assert(runs.size() == 1 && runs[0].block == 5 && runs[0].count == 3 && runs[0].slot == 4 * Block && free.size() == 2);
    free.clear();
    assert(Plan(std::vector<std::uint64_t>{1, 2}, free, Block, 48).empty());

    std::mt19937 rng(1);
    std::uint64_t moved = 0;
    for (int round = 0; round < 20000; ++round) {
        std::vector<std::uint64_t> blocks, slots;
        const unsigned density = 1 + rng() % 9;
        for (std::uint64_t b = rng() % 1000; blocks.size() < rng() % 200; ++b) if (rng() % 10 < density) blocks.push_back(b);
        for (std::uint64_t s = 0; s < 256; ++s) if (rng() % 10 < density) slots.push_back(s * Block);
        std::shuffle(slots.begin(), slots.end(), rng);
        moved += Check(blocks, slots, 1 + rng() % 60);
    }
    std::printf("repack plan: ok (%llu blocks placed)\n", static_cast<unsigned long long>(moved));
    return 0;
}
