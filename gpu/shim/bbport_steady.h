// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: a new frame on the screen at every refresh, whatever the game's own frame rate does between 20 and 30.
//
// With frame generation x2 the screen got two frames for every one of the game's: 60 a second as long as the game made 30.
// A GPU held at a low clock by the phone's heat takes 34 to 36 ms for a frame instead of 33, and the counter went 60, 56,
// 50, 60 all the time. Now a frame of the game that is late gets one generated frame more than usual (two or three in all,
// at thirds or quarters of the way), decided a frame ahead (bbport_steady_rule.h). For that:
//  - the app tells the game when the display took each frame (BB_PRESENT_SHOWN, tools/android/present/bb_present_proto.h);
//  - the frames' fences say when the GPU was done with them;
//  - frame generation is made for four frames of each of the game's, and makes one, two or three (Lsfg::ProcessFrame);
//  - all frames of a cycle go to the app at once, which shows one a refresh; nothing sleeps between them any more;
//  - the frame limit follows the display instead of the clock (FrameTime): a late frame is caught up over the next ones.
// And the game is held just below what the GPU can do (98%): at the edge its frames queue up and the controls answer 15 to
// 30 ms later, for one or two frames a second more.
//
// Only with Lossless Scaling frame generation, a frame limit, and an app that tells (Android 12). BB_STEADY=0: off, as before:
// a fixed number of generated frames, spaced by the average frame time.
#pragma once

#include <chrono>
#include <cstdint>

namespace BbSteady {
/// BB_STEADY, and a frame limit to go by.
bool Wanted();
/// How long a frame is meant to stay on the screen with `multiplier` frames for each of the game's, in microseconds; 0: not
/// known (no frame generation, no limit, not wanted).
std::uint32_t FrameMicroseconds(unsigned multiplier);
/// The most frames for one of the game's that frame generation should be made for.
unsigned Most(unsigned multiplier);

// ---- The present thread ----
struct Plan {
    unsigned frames; ///< for this frame of the game, that one included
    bool at_once;    ///< they go to the app as soon as they are recorded; false: spaced, as before
};
/// Before a frame of the game goes to frame generation. `multiplier`: the player's setting; `most`: what frame generation
/// was made for (Most).
Plan Next(unsigned multiplier, unsigned most);
/// Frame generation works between these two sync files (the caller's, closed here; -1: none).
void Generation(int began, int done);
/// The frames of this cycle are the app's: the last one's number, and the first one's sync file (closed here; -1: it was
/// complete).
void Handed(std::uint64_t last, int first_fence);
/// Frame generation stopped, or the buffers were made again: what was known of the display is void.
void Restart();
/// From the app: the display took this frame then (CLOCK_MONOTONIC).
void Shown(std::uint64_t frame, std::uint64_t ns);
/// The present thread had to wait for a free buffer.
void WaitedForBuffer(std::chrono::nanoseconds time);
/// New frames on the screen in the last second; 0: not known (the counter takes what is handed over then).
float ShownPerSecond();

// ---- The thread that holds the game to its frame limit ----
/// The time from one frame of the game to the next.
std::chrono::nanoseconds FrameTime(double limit);

// ---- The watcher (bb:Pace) ----
/// A few times a second: the GPU's clock.
void Tick();
/// Every two seconds: a line for the log every 30.
void Report();
} // namespace BbSteady
