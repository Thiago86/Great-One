// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: a line in the log for a frame of the game that took much longer than the ones around it, with what was done in it
// (how long the threads ran that every frame waits for, the memory work, page faults), and one every half a minute for all of
// them, with the GPU's time. The idea is from our Dark Souls 3 build in Bonfire. It only reads: nothing in the game goes by it.
// Each frame is told to the recorder of the main thread too, which says what that thread ran in it (src/runtime_mainrec.c).
// BB_HITCH_LOG=0: off.
#pragma once

namespace BbHitch {
/// The calling thread is the game's main thread, or got this name: the ones every frame waits for are measured.
void MainThread();
void ThreadNamed(const char* name);
/// The game submitted a frame.
void FrameSubmitted();
/// The present thread, before frame generation gets its work: whether to time it (about once a second).
bool TimeGeneration();
/// Frame generation works between these two sync files (closed here; -1: none).
void Generation(int began, int done);
} // namespace BbHitch
