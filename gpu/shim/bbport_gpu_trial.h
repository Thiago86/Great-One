// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: tries in the game itself which way of recording the frames costs the phone the least, and stays with it.
//
// The ways: render passes that a copy ends, as before; whole passes (Vulkan::Scheduler::PrepareRendering); whole passes
// drawn straight into memory instead of in tiles (Turnip's "sysmem", through the file TU_DEBUG_FILE names). They show the
// same picture and take turns of 7 s for the first minutes of play (bbport_gpu_trial_rule.h). The cost is the GPU's busy
// clock cycles for each of the game's frames, from /sys/class/kgsl where the phone lets an app read it, together with the
// process's CPU time; where it does not, the whole passes stay. The outcome goes to the log.
// BB_GPU_TRIAL=0: whole passes without a trial.
#pragma once

namespace BbGpuTrial {
/// The game submitted a frame. The first call starts the trial's thread.
void FrameSubmitted();
} // namespace BbGpuTrial
