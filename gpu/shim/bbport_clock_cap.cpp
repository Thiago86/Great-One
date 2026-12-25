// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: a ceiling on the CPU's clock while the game holds its frame limit (bbport_clock_cap.h).
#include "bbport_clock_cap.h"

#ifndef __ANDROID__
namespace BbClockCap {
void FrameSubmitted() {}
bool Holding() {
    return false;
}
} // namespace BbClockCap
#else

#include "bbport_clock_cap_rule.h"
#include "core/emulator_settings.h"

#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <sys/syscall.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace BbClockCap {
namespace {
using u32 = std::uint32_t;
using u64 = std::uint64_t;

std::atomic<u64> frames{0}, last_frame_ns{0};
std::atomic<u64> late_frames{0}, worst_ns{0}; ///< since the last summary
std::atomic<bool> holding{false};
u64 late_ns = 0; ///< a frame longer than this is late (1.5 periods)

u64 NowNs() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return u64(ts.tv_sec) * 1000000000ull + u64(ts.tv_nsec);
}

// ---- The system call ----
// struct sched_attr and its flags (linux/sched/types.h), spelled out: Bionic has them from API 37 on only.
struct SchedAttr {
    u32 size, policy;
    u64 flags;
    std::int32_t nice;
    u32 priority;
    u64 runtime, deadline, period;
    u32 util_min, util_max;
};
static_assert(sizeof(SchedAttr) == 56);
constexpr u64 KeepPolicy = 0x08, KeepParams = 0x10, UtilClampMax = 0x40;
constexpr u32 NoClamp = ~0u; ///< back to the system's own

long SetClamp(int tid, u32 clamp) {
    SchedAttr attr{};
    attr.size = sizeof(attr);
    attr.flags = KeepPolicy | KeepParams | UtilClampMax;
    attr.util_max = clamp;
    return syscall(__NR_sched_setattr, tid, &attr, 0u);
}
/// The thread's clamp, -1 when it cannot be read.
long GetClamp(int tid) {
    SchedAttr attr{};
    return syscall(__NR_sched_getattr, tid, &attr, u32(sizeof(attr)), 0u) == 0 ? long(attr.util_max) : -1;
}

/// A system call the app sandbox (seccomp) refuses raises SIGSYS: it then returns ENOSYS instead of ending the game.
void OnRefused(int, siginfo_t* info, void* context) {
    if (info->si_code == 1 /* SYS_SECCOMP */) {
        auto& machine = static_cast<ucontext_t*>(context)->uc_mcontext;
#if defined(__aarch64__)
        machine.regs[0] = u64(-ENOSYS);
        return;
#elif defined(__x86_64__)
        machine.gregs[REG_RAX] = -ENOSYS;
        return;
#endif
    }
    _exit(159);
}
/// Whether this Android lets the game clamp its own threads (17 does). errno says why not.
bool Allowed() {
    struct sigaction guard{}, before{};
    guard.sa_sigaction = OnRefused;
    guard.sa_flags = SA_SIGINFO;
    sigset_t sys, mask;
    sigemptyset(&sys);
    sigaddset(&sys, SIGSYS);
    pthread_sigmask(SIG_UNBLOCK, &sys, &mask);
    sigaction(SIGSYS, &guard, &before);
    const int self = int(gettid());
    const bool ok = SetClamp(self, 1024) == 0 && GetClamp(self) == 1024 && SetClamp(self, NoClamp) == 0;
    const int error = errno;
    sigaction(SIGSYS, &before, nullptr);
    pthread_sigmask(SIG_SETMASK, &mask, nullptr);
    errno = error;
    return ok;
}

// ---- The CPU ----
bool ReadLong(const std::string& path, long& value) {
    const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return false;
    }
    char text[64];
    const ssize_t n = read(fd, text, sizeof(text) - 1);
    close(fd);
    if (n <= 0) {
        return false;
    }
    text[n] = 0;
    char* end = nullptr;
    value = std::strtol(text, &end, 10);
    return end != text;
}

struct Cluster {
    int cpu = 0; ///< its first core
    std::string dir;
    long max_khz = 0, capacity = 0;
    double khz_time = 0, time = 0, above = 0; ///< since the last summary: clock x time, time, time over the ceiling
    std::vector<std::pair<long, u64>> before; ///< time_in_state at the last look
};

/// The clusters, slowest first; empty when they cannot be read.
std::vector<Cluster> Clusters() {
    std::vector<Cluster> out;
    for (int cpu = 0; cpu < 32; ++cpu) {
        Cluster c;
        c.cpu = cpu;
        c.dir = "/sys/devices/system/cpu/cpufreq/policy" + std::to_string(cpu);
        if (ReadLong(c.dir + "/cpuinfo_max_freq", c.max_khz)) {
            ReadLong("/sys/devices/system/cpu/cpu" + std::to_string(cpu) + "/cpu_capacity", c.capacity);
            out.push_back(std::move(c));
        }
    }
    std::ranges::sort(out, {}, &Cluster::max_khz);
    for (Cluster& c : out) {
        if (c.capacity <= 0) {
            c.capacity = 1024 * c.max_khz / out.back().max_khz;
        }
    }
    return out;
}

/// Adds the clocks since the last look: from the kernel's own count of the time at each clock, else from the clock now.
void NoteClocks(Cluster& c, int ceiling_mhz) {
    const auto add = [&](long khz, double seconds) {
        c.khz_time += double(khz) * seconds;
        c.time += seconds;
        if (ceiling_mhz && khz > ceiling_mhz * 1050l) {
            c.above += seconds;
        }
    };
    std::vector<std::pair<long, u64>> now;
    if (FILE* f = std::fopen((c.dir + "/stats/time_in_state").c_str(), "r")) {
        long khz;
        unsigned long long ticks;
        while (std::fscanf(f, "%ld %llu", &khz, &ticks) == 2) {
            now.emplace_back(khz, ticks);
        }
        std::fclose(f);
    }
    if (now.empty()) {
        long khz;
        if (ReadLong(c.dir + "/scaling_cur_freq", khz)) {
            add(khz, 2);
        }
        return;
    }
    if (now.size() == c.before.size()) {
        for (std::size_t i = 0; i < now.size(); ++i) {
            if (now[i].second > c.before[i].second) {
                add(now[i].first, double(now[i].second - c.before[i].second) / 100.0);
            }
        }
    }
    c.before = std::move(now);
}

/// The game's file loaders and the shader compilers: the player waits for them.
bool Exempt(const char* name) {
    return !std::strncmp(name, "Core.Res", 8) || !std::strncmp(name, "bb:Pso", 6);
}

/// Every thread of the game but the exempt ones gets the clamp. Returns how many changed.
int Apply(u32 clamp) {
    int changed = 0;
    DIR* dir = opendir("/proc/self/task");
    if (!dir) {
        return 0;
    }
    while (const dirent* entry = readdir(dir)) {
        const int tid = std::atoi(entry->d_name);
        if (tid <= 0) {
            continue;
        }
        char path[64], name[32] = {};
        std::snprintf(path, sizeof(path), "/proc/self/task/%d/comm", tid);
        if (const int fd = open(path, O_RDONLY | O_CLOEXEC); fd >= 0) {
            [[maybe_unused]] const ssize_t n = read(fd, name, sizeof(name) - 1);
            close(fd);
        }
        // Threads inherit the clamp of the one that made them.
        const u32 wanted = clamp != NoClamp && Exempt(name) ? 1024u : clamp;
        const long has = GetClamp(tid);
        if (has != (wanted == NoClamp ? 1024 : long(wanted)) && SetClamp(tid, wanted) == 0) {
            ++changed;
        }
    }
    closedir(dir);
    return changed;
}

// ---- The watcher ----
void Watch(double limit, long fixed_mhz) {
    pthread_setname_np(pthread_self(), "bb:ClockCap");
    std::vector<Cluster> clusters = Clusters();
    if (clusters.empty() || clusters.front().max_khz < 3000000) {
        std::printf("CPU ceiling: off (%s)\n",
                    clusters.empty() ? "the CPU's clocks cannot be read" : "this CPU has slow cores of its own for light work");
        return;
    }
    if (!Allowed()) {
        std::printf("CPU ceiling: off (this Android does not let a game limit its clocks: %s)\n", std::strerror(errno));
        return;
    }
    const Cluster& base = clusters.front();
    // The governor takes a quarter more than the clamp asks for.
    const auto clamp_of = [&](int mhz) {
        return mhz ? u32(std::clamp(double(mhz) * 1000 / double(base.max_khz) * double(base.capacity) / 1.25, 64.0, 1024.0))
                   : NoClamp;
    };
    std::string text;
    for (const Cluster& c : clusters) {
        char part[64];
        std::snprintf(part, sizeof(part), "%sfrom core %d %.2f GHz (capacity %ld)", text.empty() ? "" : ", ", c.cpu,
                      double(c.max_khz) / 1e6, c.capacity);
        text += part;
    }
    char governor[32] = "?";
    if (FILE* f = std::fopen((base.dir + "/scaling_governor").c_str(), "r")) {
        [[maybe_unused]] const int n = std::fscanf(f, "%31s", governor);
        std::fclose(f);
    }
    std::printf("CPU ceiling: on for the %.0f FPS limit (%s; governor %s); BB_CPU_CAP=0: off\n", limit, text.c_str(), governor);
    std::fflush(stdout);

    Rule rule{limit};
    int ceiling = 0, looks = 0, lost = 0;
    u64 count = frames.load(), at = last_frame_ns.load(), summary_count = count, summary_at = at;
    double busy_sum = 0;
    int busy_count = 0;
    for (Cluster& c : clusters) {
        NoteClocks(c, 0);
        c.khz_time = c.time = c.above = 0;
    }
    while (true) {
        std::this_thread::sleep_for(std::chrono::seconds(2));
        const u64 now_count = frames.load(), now_at = last_frame_ns.load();
        const double fps = now_at > at ? double(now_count - count) * 1e9 / double(now_at - at) : 0;
        count = now_count, at = now_at;
        long busy = -1;
        if (!ReadLong("/sys/class/kgsl/kgsl-3d0/gpu_busy_percentage", busy)) {
            busy = -1;
        } else {
            busy_sum += double(busy), ++busy_count;
        }
        for (Cluster& c : clusters) {
            NoteClocks(c, ceiling);
        }
        const int next = fixed_mhz ? int(fixed_mhz) : rule.Step(fps, int(busy));
        if (next != ceiling) {
            holding.store(next != 0, std::memory_order_relaxed);
            Apply(clamp_of(next));
            if (next) {
                std::printf("CPU ceiling: %.1f GHz (%.1f FPS, GPU %ld%% busy)\n", next / 1000.0, fps, busy);
            } else {
                std::printf("CPU ceiling: none (%.1f FPS, GPU %ld%% busy: loading)\n", fps, busy);
            }
            std::fflush(stdout);
            ceiling = next;
        } else if (ceiling && looks % 2 == 0) {
            lost += Apply(clamp_of(ceiling)); // threads made since, or changed by the system
        }
        if (++looks % 30 == 0) {
            const double seconds = double(at - summary_at) / 1e9;
            if (seconds > 0) {
                std::printf("CPU ceiling 60 s: %.1f GHz now; %.1f FPS, %llu late frames, worst %.0f ms; clocks", ceiling / 1000.0,
                            double(count - summary_count) / seconds, (unsigned long long)late_frames.exchange(0),
                            double(worst_ns.exchange(0)) / 1e6);
                for (Cluster& c : clusters) {
                    std::printf("%s %.2f GHz (%.0f%% of the time above the ceiling)", &c == &clusters.front() ? "" : ",",
                                c.time > 0 ? c.khz_time / c.time / 1e6 : 0.0, c.time > 0 ? c.above / c.time * 100 : 0.0);
                    c.khz_time = c.time = c.above = 0;
                }
                std::printf("; GPU %.0f%% busy; %d clamps set again\n", busy_count ? busy_sum / busy_count : -1.0, lost);
                std::fflush(stdout);
            }
            summary_count = count, summary_at = at, busy_sum = 0, busy_count = 0, lost = 0;
        }
    }
}
} // namespace

void FrameSubmitted() {
    static const bool wanted = [] {
        const char* env = std::getenv("BB_CPU_CAP");
        const unsigned limit = EmulatorSettings.GetFrameLimit();
        if ((env && env[0] == '0') || limit == 0 || limit > 45) {
            return false;
        }
        late_ns = 1500000000ull / limit;
        const char* fixed = std::getenv("BB_CPU_CAP_MHZ");
        std::thread(Watch, double(limit), fixed ? std::strtol(fixed, nullptr, 10) : 0l).detach();
        return true;
    }();
    if (!wanted) {
        return;
    }
    const u64 now = NowNs(), last = last_frame_ns.exchange(now, std::memory_order_relaxed);
    frames.fetch_add(1, std::memory_order_relaxed);
    if (last && now - last > late_ns && now - last < 1000000000ull) {
        late_frames.fetch_add(1, std::memory_order_relaxed);
        if (now - last > worst_ns.load(std::memory_order_relaxed)) {
            worst_ns.store(now - last, std::memory_order_relaxed);
        }
    }
}

bool Holding() {
    return holding.load(std::memory_order_relaxed);
}
} // namespace BbClockCap
#endif
