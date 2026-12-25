// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: when the game goes over to fewer frames of its own and more generated ones, and back (bbport_pace.h). No
// system calls here, so the rule is tested on a PC (tests/test_pace.cpp).
//
// One look every 2 s: the game's frame rate, the GPU's load, Android's thermal status and headroom (1.0 is where the
// phone takes the clocks away for good, 0.1 is about 3 degrees).
//   over: for 10 s the headroom is 0.96 or more, or the status severe: at 30 frames a second the clocks would go down
//         a minute or two later. Or they have gone down: over 16 s at most 27.5 frames came with the GPU nearly full.
//   back: after a while the phone is cooler (0.90 or less for 20 s) and the GPU has room for the bigger load. A return
//         that did not last doubles the next while.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace BbPace {

class Rule {
public:
    static constexpr unsigned Limit = 30, LowLimit = 20, LowMultiplier = 3;
    static constexpr double Hot = 0.96, Cool = 0.90;

    struct Look {
        double fps = 0;        ///< the game's own frames a second since the last look
        int busy = -1;         ///< the GPU's load in %, -1: not known
        double headroom = NAN; ///< NaN: not known
        int status = 0;        ///< 3: severe
    };

    /// True while the game should make fewer frames of its own.
    bool Step(const Look& look) {
        ++looks_here;
        // Loading, a menu, the app coming back: nothing to judge by.
        if (look.fps < 8) {
            count = hot_looks = cool_looks = 0;
            return low;
        }
        last = look;
        const bool known = std::isfinite(look.headroom);
        if (!low) {
            hot_looks = look.status >= 3 || (known && look.headroom >= Hot) ? hot_looks + 1 : 0;
            short_looks[next++ % Window] = look.fps <= 27.5 && look.busy >= 88;
            count = std::min(count + 1, Window);
            const bool full = count == Window && std::ranges::count(short_looks, true) >= int(Window) - 1;
            if (hot_looks >= 5 || full) {
                // Hot again soon after going back: it was too early.
                stay = looks_here < 75 && returned ? std::min(stay * 2, 300) : 45;
                Move(true);
            }
            return low;
        }
        // 30 x 2 costs the GPU about 1.3 times what 20 x 3 does.
        const bool room = look.busy < 0 || look.busy <= 75;
        const bool cool = known ? look.headroom <= Cool && look.status <= 2 : look.busy >= 0 && look.busy <= 55;
        cool_looks = cool && room ? cool_looks + 1 : 0;
        if (looks_here >= stay && cool_looks >= 10) {
            returned = true;
            Move(false);
        }
        return low;
    }
    [[nodiscard]] bool Low() const { return low; }
    [[nodiscard]] const Look& Last() const { return last; }

private:
    static constexpr std::size_t Window = 8;

    void Move(bool to) {
        low = to;
        count = 0;
        hot_looks = cool_looks = looks_here = 0;
    }

    bool low = false;
    std::array<bool, Window> short_looks{};
    std::size_t next = 0, count = 0;
    int hot_looks = 0, cool_looks = 0;
    int looks_here = 0;    ///< looks since the last change
    int stay = 45;         ///< looks at the lower rate before the way back is open (90 s)
    bool returned = false; ///< it went back this session
    Look last{};
};

} // namespace BbPace
