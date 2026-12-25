// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: where the processor's time goes, in the log: for 3 s, 2.5 and 7.5 minutes into the game, every thread is
// asked every 4 ms of CPU time where it is (SIGPROF). Addresses only: the game's functions by their place in its file,
// libbbgpu.so's by offset (llvm-symbolizer with the unstripped library names them). It costs nothing the rest of the time.
// BB_CPU_SAMPLE=0: off, as in online play.
#pragma once

namespace BbCpuSample {
/// The game submitted a frame. The first call starts the clock.
void FrameSubmitted();
} // namespace BbCpuSample
