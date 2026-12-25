// SPDX-License-Identifier: GPL-3.0-or-later
// What a render pass read of the buffers copies write into, and which passes get a command buffer for their copies
// (gpu/shim/bbport_pass_copies.h).
//   clang++ -std=c++20 -UNDEBUG -Igpu/shim tests/test_pass_copies.cpp -o pass-copies-test && ./pass-copies-test
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>

#include "bbport_pass_copies.h"

using BbPassCopies::PassReads;
using BbPassCopies::SplitPasses;

namespace {
struct Read {
    int buffer;
    std::uint64_t start, end;
};

/// Against a list of everything read: never a missed overlap, and none that is not there in the 256-byte cells.
void AgainstAList() {
    static const int names[4] = {};
    const std::uint64_t sizes[4] = {1ull << 32, 1ull << 20, 70000, 256};
    PassReads reads;
    for (int b = 0; b < 3; ++b) {
        assert(!reads.Followed(&names[b], sizes[b])); // the first copy into it: what the pass read is not known
        assert(reads.Followed(&names[b], sizes[b]));
    }
    std::mt19937_64 rng{7};
    std::vector<Read> list;
    long checks = 0, overlaps = 0;
    for (int pass = 0; pass < 3000; ++pass) {
        reads.Begin();
        list.clear();
        for (int i = 0; i < 60; ++i) {
            const int b = int(rng() % 3);
            const std::uint64_t start = rng() % sizes[b], end = std::min(sizes[b], start + 1 + rng() % 5000);
            if (rng() % 3) {
                reads.Add(&names[b], start, end);
                list.push_back({b, start, end});
                continue;
            }
            bool exact = false, cells = false;
            for (const Read& r : list) {
                exact |= r.buffer == b && r.start < end && start < r.end;
                cells |= r.buffer == b && r.start >> 8 <= (end - 1) >> 8 && start >> 8 <= (r.end - 1) >> 8;
            }
            const bool said = reads.Overlaps(&names[b], start, end);
            assert(!exact || said);
            assert(said == cells);
            ++checks;
            overlaps += said;
        }
    }
    std::printf("%ld checks, %ld overlaps\n", checks, overlaps);
    assert(overlaps > 1000 && overlaps < checks);

    // A buffer no copy wrote into: its reads are not noted, so a copy into it may not go in front.
    reads.Add(&names[3], 0, 256);
    assert(reads.Overlaps(&names[3], 0, 256));
    // Past the end, an empty range, another buffer at the same address.
    assert(reads.Overlaps(&names[2], sizes[2] + 4096, sizes[2] + 4100));
    reads.Begin();
    assert(!reads.Overlaps(&names[2], 10, 10));
    assert(!reads.Overlaps(&names[2], 0, sizes[2]));
    reads.Add(&names[2], sizes[2] - 1, sizes[2] + 100000);
    assert(reads.Overlaps(&names[2], sizes[2] - 1, sizes[2]));
    assert(!reads.Followed(&names[2], 1 << 16));
    assert(reads.Followed(&names[2], 1 << 16));
    assert(!reads.Overlaps(&names[2], 0, 1 << 16));
}

/// The marks count to 65535 and start again: an old one may count once more, a new one always does.
void ManyPasses() {
    static const int name = 0;
    PassReads reads;
    reads.Followed(&name, 1 << 20);
    for (int pass = 0; pass < 200000; ++pass) {
        reads.Begin();
        reads.Add(&name, 4096, 8192);
        assert(reads.Overlaps(&name, 5000, 5001));
        assert(!reads.Overlaps(&name, 8192, 9000));
    }
}

void ManyBuffers() {
    static const int names[100] = {};
    PassReads reads;
    int followed = 0;
    for (const int& name : names) {
        reads.Followed(&name, 4096);
        followed += reads.Followed(&name, 4096);
    }
    assert(followed == 24);
    reads.Begin();
    assert(reads.Overlaps(&names[99], 0, 4)); // not followed: as before, the copy ends the pass
    assert(!reads.Overlaps(&names[0], 0, 4));
}

void Splits() {
    SplitPasses passes;
    assert(!passes.Wants(1));
    passes.Missed(1);
    assert(!passes.Wants(1)); // once may be chance
    passes.Missed(1);
    assert(passes.Wants(1) && !passes.Wants(2));
    for (int i = 0; i < 100; ++i) passes.Ended(1, 12);
    assert(passes.Wants(1));
    int frames = 0;
    while (passes.Wants(1)) {
        passes.Ended(1, 0); // the copies are gone (another place in the game)
        ++frames;
    }
    std::printf("given up after %d passes without a copy\n", frames);
    assert(frames > 10 && frames < 60);
    // More passes than there is room for: the one used last stays.
    passes.Missed(5);
    passes.Missed(5);
    for (std::uint64_t key = 100; key < 400; ++key) {
        passes.Missed(key);
        passes.Ended(5, 3);
    }
    assert(passes.Wants(5));
}
} // namespace

int main() {
    AgainstAList();
    ManyPasses();
    ManyBuffers();
    Splits();
    std::printf("pass copies: ok\n");
    return 0;
}
