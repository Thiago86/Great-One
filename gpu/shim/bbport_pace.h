// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: 60 frames a second on the screen of a phone that is getting hot: 20 of the game's own and two generated
// ones after each, instead of 30 and one.
//
// Without a cooler a phone gives off less heat than the game makes at 30 frames a second, and after some minutes it lowers
// its clocks (a Galaxy S25 Ultra: the GPU from about 600 to 350 MHz, once to 160): 30 x 2 become 21 to 26 x 2, another
// number every second. 20 x 3 is a third less work for the CPU and about a fifth less for the GPU, and the screen still
// gets 60. It starts shortly before the clocks go down (bbport_pace_rule.h) and ends once the phone is cooler. The game's
// own speed does not change: its steps follow the real frame time (bbport_frame_rate.h). The controls answer later
// meanwhile: a real frame every 50 ms instead of 33.
//
// Only with frame generation on, at the 30 FPS limit, and where the game keeps its speed at 20 frames a second. The app follows the "Pace: ..." lines of the log (MainActivity).
// BB_HEAT_MODE=0: off.
#pragma once

namespace BbPace {
/// The frame limit that holds now: BB_FPS_LIMIT, or 20 while the phone is hot; 0: none.
unsigned Limit();
/// 20 for a phone that is hot. The game's step may be longer then: a frame that takes a little more than 1/20 s
/// must not slow the game down (bbport_frame_rate.cpp).
bool Low();
/// Frames on the screen for each of the game's: `asked` (0: frame generation is off), or 3 while the phone is hot. The
/// presenter asks before every frame, which is also how frame generation is known to be on.
unsigned Multiplier(unsigned asked);
/// What the presenter runs now (0: nothing): the game makes fewer frames only once the ones in between are there.
void Running(unsigned multiplier);
/// Frame generation stands still (a movie) or goes on: without it the game keeps its limit.
void PauseGeneration(bool paused);
/// It could not be started with Multiplier's number: not tried again in this session.
void GenerationFailed();
/// The game submitted a frame. The first call starts the watcher thread.
void FrameSubmitted();
/// Android's thermal status and headroom (NaN: unknown), every few seconds (bbport_adpf.cpp).
void NoteThermal(int status, float headroom);
} // namespace BbPace
