// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: a ceiling on the CPU's clock while the game holds its frame limit.
//
// At a 30 FPS limit the game needs a third of what a Snapdragon 8 Elite's CPU can do. The phone's governor still
// answers every frame's burst of work with 2.4 to 3.5 GHz, the clocks that cost the most per instruction, and then
// the threads wait for the next frame. Measured on a Galaxy S25 Ultra at the same 29 FPS: 7.1 W with the clocks
// above 2 GHz, 6.0 W with them at 1.6 to 2.0 GHz. That difference is heat, and heat is what ends the 30 FPS.
//
// Since Android 17 an app may ask for a utilization clamp on its own threads (sched_setattr, uclamp.max), which the
// governor of this chip follows; whether the phone's kernel grants it is tried first, step by step (the S25 Ultra's
// answered EPERM to the first try, version 13). Where it does, the ceiling moves by what the frame rate says
// (bbport_clock_cap_rule.h) and is lifted while the game loads; where a clamp can only go down, a mild one stays for
// the session; where it is refused, the performance hint session is tried in its three ways and the one that needs
// the lowest clocks stays (bbport_hint_trial.h, BB_HINT_TRIAL=0: not). Only on phones whose cores are all fast ones
// (3 GHz and more) and with a frame limit of 45 or less; elsewhere, on older Android and with BB_CPU_CAP=0 nothing
// changes. BB_CPU_CAP_MHZ=N holds the ceiling at N.
#pragma once

namespace BbClockCap {
/// The game submitted a frame. The first call starts the watcher thread.
void FrameSubmitted();
/// The ceiling holds now: nothing should ask Android for faster clocks (bbport_adpf.cpp).
bool Holding();
} // namespace BbClockCap
