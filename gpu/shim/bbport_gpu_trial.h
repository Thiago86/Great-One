// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: tries in the game itself which way of recording the frames costs the phone the least, and stays with it.
//
// The ways: render passes that a copy ends, as before; whole passes (Vulkan::Scheduler::PrepareRendering), the way it starts
// with; and, only where TU_DEBUG_FILE names a file (the launcher sets none), whole passes drawn straight into memory instead
// of in tiles (Turnip's "sysmem"). They show the same picture and take turns of a few frames for a minute of play
// (bbport_gpu_trial_rule.h). The cost is the GPU's own time for each of the game's frames (vk_gpu_time.h) together with the
// process's CPU time. The outcome goes to the log.
// Until version 15 it asked the kernel for the GPU's load and waited, with the passes as before, for one: on a phone that
// said 0 it waited for good.
// BB_GPU_TRIAL=0: whole passes without a trial.
#pragma once

namespace BbGpuTrial {
/// The game submitted a frame. The first call starts the trial's thread.
void FrameSubmitted();
} // namespace BbGpuTrial
