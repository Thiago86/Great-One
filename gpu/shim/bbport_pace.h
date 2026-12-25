// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: a steady 24 FPS instead of an uneven 21 to 26 while a hot phone cannot hold 30.
//
// Without a cooler a phone lowers its GPU's clock after some minutes of play (a Galaxy S25 Ultra: from about 600 to
// 350 MHz), and 30 FPS become 21 to 26, another number every second. On a 60 Hz display such frames stay up for one
// refresh or two in no order, with frame generation too. 24 is a rate the hot phone can keep: every frame then lasts
// as long as the last one, 24 x 2 = 48 fills a 48 Hz display mode exactly (the app switches it: MainActivity reads the
// "Pace: ..." lines of the log), and the lower load lets the phone cool. The game's own speed does not change: its
// steps follow the real frame time (bbport_frame_rate.h). 30 comes back once the GPU has room again.
//
// Only at the 30 FPS limit and where an app may read the GPU's load (/sys/class/kgsl). BB_HEAT_PACE=0: off.
#pragma once

namespace BbPace {
/// The frame limit that holds now: BB_FPS_LIMIT, or 24 while the phone cannot keep 30; 0: none.
unsigned Limit();
/// The game submitted a frame. The first call starts the watcher thread.
void FrameSubmitted();
} // namespace BbPace
