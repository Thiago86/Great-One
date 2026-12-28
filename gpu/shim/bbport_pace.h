// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: a phone that is getting hot makes fewer frames of the game's own, and the screen keeps its 60.
//
// Without a cooler a phone gives off less heat than the game makes at 30 frames a second, and after some minutes it lowers
// its clocks (a Galaxy S25 Ultra: the GPU from about 600 to 350 MHz, once to 160). Before that the game's limit goes down,
// a little at a time and no lower than 20 (bbport_pace_rule.h), and frame generation makes the frames that are missing
// (bbport_steady.h): 27 of the game's own are 33 generated ones. The game's own speed does not change: its steps follow the
// real frame time (bbport_frame_rate.h). The controls answer a little later meanwhile.
//
// Only with frame generation on, at the 30 FPS limit, and where the game keeps its speed down to 20 frames a second.
// BB_HEAT_MODE=0: off.
#pragma once

namespace BbPace {
/// The most frames a second the game makes now: BB_FPS_LIMIT, or less (20 at least) while the phone is hot; 0: no limit.
double Limit();
/// The game's step may be longer than the 1/20 s it is cut to: at 20 frames a second every other frame takes a little more,
/// and cut they would add up to a slower game (bbport_frame_rate.cpp).
bool LongSteps();
/// Whether frame generation runs; the presenter says so before every frame. Without it nothing makes the frames in between.
void Generating(bool on);
/// The game submitted a frame. The first call starts the watcher thread.
void FrameSubmitted();
/// Android's thermal status and headroom (NaN: unknown), every few seconds (bbport_adpf.cpp).
void NoteThermal(int status, float headroom);
} // namespace BbPace
