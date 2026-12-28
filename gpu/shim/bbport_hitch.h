// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: a line in the log for a frame of the game that took much longer than the ones around it, with what was done in it
// (how long the threads ran that every frame waits for, the memory work, page faults), and the totals once a minute. The idea
// is from our Dark Souls 3 build in Bonfire. It costs a few reads a frame. BB_HITCH_LOG=0: off.
#pragma once

namespace BbHitch {
/// The calling thread is the game's main thread, or got this name: the ones every frame waits for are measured.
void MainThread();
void ThreadNamed(const char* name);
/// The game submitted a frame.
void FrameSubmitted();
} // namespace BbHitch
