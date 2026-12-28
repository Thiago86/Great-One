// SPDX-License-Identifier: GPL-2.0-or-later
// Great-One (from our Dark Souls 3 build in Bonfire): which free slots the arena repack gives to the copies it moves (BufferCache::RepackResidency).
#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

namespace BbRepack {

/// `count` blocks from `block` on go to the slots from byte offset `slot` on. `first` is the index of the first of them in
/// the list Plan was given.
struct Run {
    std::uint64_t block;
    std::uint64_t slot;
    std::uint64_t first;
    std::uint64_t count;
};

/// The blocks of `blocks` (ascending, no block twice) get slots of `free` (byte offsets, each a multiple of `block_size`, in
/// any order; the ones given out leave it, the rest stay in descending order), in `max_runs` runs at most, the longest first.
/// Neighbouring blocks get neighbouring slots where there are any: the GPU driver takes about as long to bind a run of blocks
/// as a single one, and a bind for each 16 KiB block (2048 at once) held the GPU for 30 to 60 ms. Blocks that got no slot are
/// in none of the runs, which come in the order of the blocks.
inline std::vector<Run> Plan(std::span<const std::uint64_t> blocks, std::vector<std::uint64_t>& free, std::uint64_t block_size,
                             std::size_t max_runs) {
    struct Span {
        std::uint64_t begin;
        std::uint64_t count;
        std::uint64_t first;
    };
    if (!std::is_sorted(free.begin(), free.end(), std::greater<>{})) {
        std::sort(free.begin(), free.end(), std::greater<>{});
    }
    std::vector<Span> holes;
    for (auto it = free.rbegin(); it != free.rend(); ++it) {
        if (!holes.empty() && holes.back().begin + holes.back().count * block_size == *it) {
            ++holes.back().count;
        } else {
            holes.push_back({*it, 1, 0});
        }
    }
    std::vector<Span> wanted;
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        if (!wanted.empty() && wanted.back().begin + wanted.back().count == blocks[i]) {
            ++wanted.back().count;
        } else {
            wanted.push_back({blocks[i], 1, i});
        }
    }
    std::stable_sort(wanted.begin(), wanted.end(), [](const Span& a, const Span& b) { return a.count > b.count; });
    std::vector<Run> runs;
    for (Span want : wanted) {
        if (runs.size() >= max_runs) {
            break;
        }
        while (want.count != 0 && runs.size() < max_runs) {
            // The smallest hole that holds the whole run, else the largest one.
            Span* best = nullptr;
            for (Span& hole : holes) {
                if (hole.count == 0) {
                    continue;
                }
                const bool fits = hole.count >= want.count;
                const bool best_fits = best && best->count >= want.count;
                if (!best || (fits && (!best_fits || hole.count < best->count)) || (!fits && !best_fits && hole.count > best->count)) {
                    best = &hole;
                }
            }
            if (!best) {
                break; // no slot left
            }
            const std::uint64_t take = std::min(best->count, want.count);
            runs.push_back({want.begin, best->begin, want.first, take});
            best->begin += take * block_size;
            best->count -= take;
            want.begin += take;
            want.first += take;
            want.count -= take;
        }
    }
    free.clear();
    for (auto hole = holes.rbegin(); hole != holes.rend(); ++hole) {
        for (std::uint64_t i = hole->count; i-- > 0;) {
            free.push_back(hole->begin + i * block_size);
        }
    }
    std::sort(runs.begin(), runs.end(), [](const Run& a, const Run& b) { return a.first < b.first; });
    return runs;
}

} // namespace BbRepack
