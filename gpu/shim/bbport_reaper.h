// SPDX-License-Identifier: GPL-2.0-or-later
// Great-One (from our Dark Souls 3 build in Bonfire): GPU memory goes back to the driver on a thread of its own ("bb:Reaper").
// Freeing an image or a 64 MiB block of copies takes the driver up to tens of milliseconds (the pages leave the GPU's page
// tables and the kernel takes them back), and it ran on the drawing thread, in the middle of a frame.
#pragma once

#include <cstdint>
#include <functional>

namespace BbReaper {

/// Runs `free` on the reaper's thread, one after another in the order of the calls. `bytes`: the memory it gives back (the
/// backlog is limited by it, and the log's line counts it). The caller must be done with what it frees, the GPU too.
void Push(std::uint64_t bytes, std::function<void()> free);

/// Returns once everything pushed before is freed: before a second try at memory that ran out, and before the device goes.
/// Whether there was anything to wait for. Not for code that `free` runs.
bool Drain();

/// Since the start, for the log: frees done on the thread, and the time they took it.
struct Totals {
    std::uint64_t frees = 0, bytes = 0, ns = 0;
};
Totals Done();

} // namespace BbReaper
