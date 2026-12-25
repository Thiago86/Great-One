// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: copies that go in front of a render pass (Vulkan::Scheduler::TryHoist): what the pass's draws read, and
// which passes are worth a command buffer for their copies. No Vulkan here, so it is tested on a PC
// (tests/test_pass_copies.cpp).
#pragma once

#include <sys/mman.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace BbPassCopies {

/// What the draws of the running pass read of the buffers that copies write into: a mark of the pass on every 256 bytes.
/// Noting a read is a short fill and forgetting a pass is one addition; sorted ranges took ~1 ms for the ~10,000 reads
/// of a whole G-buffer pass. Too coarse only ever means a copy that ends the pass, as before.
class PassReads {
public:
    static constexpr unsigned CellShift = 8;

    PassReads() = default;
    PassReads(const PassReads&) = delete;
    PassReads& operator=(const PassReads&) = delete;
    ~PassReads() {
        for (const Table& table : tables) {
            munmap(table.marks, table.cells * sizeof(Mark));
        }
    }

    /// A new pass: nothing read yet.
    void Begin() noexcept {
        // 0 means never. After 65535 passes a mark that old counts as this pass's: one copy more ends it.
        if (++pass == 0) {
            pass = 1;
        }
    }

    /// A draw reads [start, end) of `buffer`. Only buffers a copy has written into are followed (Followed).
    void Add(const void* buffer, std::uint64_t start, std::uint64_t end) noexcept {
        const Table* table = Find(buffer);
        if (!table || end <= start) {
            return;
        }
        const std::size_t first = std::min<std::uint64_t>(start >> CellShift, table->cells);
        const std::size_t last = std::min<std::uint64_t>(((end - 1) >> CellShift) + 1, table->cells);
        std::fill(table->marks + first, table->marks + std::max(first, last), pass);
    }

    /// Whether a draw of the pass read any of [start, end); true for a buffer that is not followed (its reads were not
    /// noted) and past the end of one that is.
    [[nodiscard]] bool Overlaps(const void* buffer, std::uint64_t start, std::uint64_t end) const noexcept {
        const Table* table = Find(buffer);
        if (!table) {
            return true;
        }
        if (end <= start) {
            return false;
        }
        const std::uint64_t first = start >> CellShift, last = ((end - 1) >> CellShift) + 1;
        if (last > table->cells) {
            return true;
        }
        return std::find(table->marks + first, table->marks + last, pass) != table->marks + last;
    }

    /// A copy writes into `buffer` (of `size` bytes). True: its reads were noted since the pass began. False: they are
    /// from the next pass on, and this copy has to end the pass.
    bool Followed(const void* buffer, std::uint64_t size) {
        const std::size_t cells = std::size_t((size + (1u << CellShift) - 1) >> CellShift);
        if (Table* table = const_cast<Table*>(Find(buffer))) {
            if (table->cells == cells) {
                return true;
            }
            // Another buffer at the address of one that is gone.
            munmap(table->marks, table->cells * sizeof(Mark));
            *table = tables.back();
            tables.pop_back();
        }
        if (cells == 0 || tables.size() >= MaxBuffers) {
            return false;
        }
        // Address space only: a page of marks takes memory once something in its 512 KiB of the buffer is read.
        void* marks = mmap(nullptr, cells * sizeof(Mark), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (marks != MAP_FAILED) {
            tables.push_back({buffer, static_cast<Mark*>(marks), cells});
            filter |= Bit(buffer);
        }
        return false;
    }

private:
    using Mark = std::uint16_t;
    static constexpr std::size_t MaxBuffers = 24;
    struct Table {
        const void* buffer;
        Mark* marks;
        std::size_t cells;
    };
    static std::uint64_t Bit(const void* buffer) noexcept {
        return std::uint64_t{1} << ((reinterpret_cast<std::uintptr_t>(buffer) * 0x9E3779B97F4A7C15ull) >> 58);
    }
    [[nodiscard]] const Table* Find(const void* buffer) const noexcept {
        if (!(filter & Bit(buffer))) {
            return nullptr; // most of a draw's buffers: no copy writes into them
        }
        for (const Table& table : tables) {
            if (table.buffer == buffer) {
                return &table;
            }
        }
        return nullptr;
    }
    std::vector<Table> tables;
    std::uint64_t filter = 0; ///< a bit per followed buffer (never taken back)
    Mark pass = 1;
};

/// Which render passes get a command buffer of their own, so that the one before it stays open for the pass's copies: a
/// score by the pass's attachments. Copies that ended the pass raise it, a pass that needed none lowers it.
class SplitPasses {
public:
    /// The pass with these attachments begins.
    [[nodiscard]] bool Wants(std::uint64_t key) const noexcept {
        for (const Entry& e : entries) {
            if (e.key == key) {
                return e.score >= Enough;
            }
        }
        return false;
    }
    /// A copy could not go in front of the pass because its first commands were handed over already.
    void Missed(std::uint64_t key) noexcept {
        Entry& e = Get(key);
        e.score = std::min(e.score + 4, Most);
    }
    /// A pass with a command buffer of its own ended; `copies` went in front of it.
    void Ended(std::uint64_t key, unsigned copies) noexcept {
        Entry& e = Get(key);
        // One command buffer more costs about what one interrupted pass does.
        e.score = copies >= 2 ? std::min(e.score + 2, Most) : std::max(e.score - 1, 0);
    }

private:
    static constexpr int Enough = 8, Most = 48;
    struct Entry {
        std::uint64_t key = 0;
        std::uint64_t used = 0;
        int score = 0;
    };
    Entry& Get(std::uint64_t key) noexcept {
        ++clock;
        Entry* oldest = &entries[0];
        for (Entry& e : entries) {
            if (e.key == key) {
                e.used = clock;
                return e;
            }
            if (e.used < oldest->used) {
                oldest = &e;
            }
        }
        *oldest = {key, clock, 0};
        return *oldest;
    }
    std::array<Entry, 32> entries{};
    std::uint64_t clock = 0;
};

} // namespace BbPassCopies
