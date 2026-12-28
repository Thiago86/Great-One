// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: how many frames of its own the game makes on a phone that is getting hot (bbport_pace.h). No system calls
// here, so the rule is tested on a PC (tests/test_pace.cpp).
//
// One look every 2 s at Android's thermal headroom: 1.0 is where the phone takes the clocks away for good (a Galaxy S25
// Ultra: the GPU down to 160 MHz, and 25 frames a second), 0.1 is about 3 degrees. From 0.92 on the game makes fewer
// frames, 20 at 0.99. Each frame less is heat less, so the phone settles somewhere in between, at the number of frames it
// can give off the heat of. The way down takes some seconds, the way back more.
#pragma once

#include <algorithm>
#include <cmath>

namespace BbPace {

class Rule {
public:
    static constexpr double Usual = 30, Least = 20;
    static constexpr double Warm = 0.92, Hot = 0.99;

    struct Look {
        double fps = 0;        ///< the game's own frames a second since the last look
        double headroom = NAN; ///< NaN: not known
        int status = 0;        ///< 3: severe
    };

    /// The game's frames a second from now on, Least to Usual.
    double Step(const Look& look) {
        // Loading, a menu, the app coming back: nothing to judge by.
        if (look.fps < 8) {
            return limit;
        }
        double want = Usual;
        if (std::isfinite(look.headroom)) {
            // It comes in hundredths, a frame and a half each: the mean of the last looks.
            headroom = std::isfinite(headroom) ? headroom + (look.headroom - headroom) * 0.2 : look.headroom;
        }
        if (look.status >= 3) {
            want = Least;
        } else if (std::isfinite(look.headroom)) {
            want = Usual - (Usual - Least) * std::clamp((headroom - Warm) / (Hot - Warm), 0.0, 1.0);
        } else if (look.status == 2) {
            want = (Usual + Least) / 2; // no headroom on this phone, but it is close
        }
        if (want < limit) {
            limit = std::max(want, limit - (look.status >= 3 ? 1.5 : 0.5));
        } else if (want > limit + 0.3 || want >= Usual) {
            limit = std::min(want, limit + 0.2);
        }
        return limit;
    }
    [[nodiscard]] double Limit() const { return limit; }

private:
    double limit = Usual, headroom = NAN;
};

} // namespace BbPace
