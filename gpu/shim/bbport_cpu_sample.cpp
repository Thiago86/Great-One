// SPDX-License-Identifier: GPL-3.0-or-later
// Great-One: where the processor's time goes (bbport_cpu_sample.h).
#include "bbport_cpu_sample.h"

#include "../../src/guest_cpu.h"

#include <dlfcn.h>
#include <pthread.h>
#include <signal.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace BbCpuSample {
namespace {
struct Sample {
    std::uint64_t pc = 0;     ///< in the game's code: its address there, else the native one
    std::uint32_t tid = 0;
    std::uint32_t in_game = 0;
};
constexpr unsigned Most = 6000;
constexpr int Seconds = 3;
std::atomic<Sample*> samples{nullptr};
std::atomic<unsigned> used{0};

void Take(int, siginfo_t*, void* context) {
    const int saved = errno;
    if (Sample* const all = samples.load(std::memory_order_acquire)) {
        if (const unsigned i = used.fetch_add(1, std::memory_order_relaxed); i < Most) {
            GuestRegs regs;
            const bool in_game = guest_cpu_signal_regs(context, &regs) == GUEST_CPU_IN_GUEST;
            all[i] = {in_game ? regs.rip : guest_cpu_host_pc(context), std::uint32_t(syscall(SYS_gettid)), in_game};
        }
    }
    errno = saved;
}

/// "GXWorker:3" and "GXWorker:4" are GXWorker.
std::string ThreadName(std::uint32_t tid) {
    char path[64], text[32] = "?";
    std::snprintf(path, sizeof(path), "/proc/self/task/%u/comm", tid);
    if (std::FILE* f = std::fopen(path, "r")) {
        if (!std::fgets(text, sizeof(text), f)) {
            text[0] = '?', text[1] = 0;
        }
        std::fclose(f);
    }
    std::string name = text;
    while (name.size() > 1 && (name.back() == '\n' || name.back() == ':' || name.back() == '-' || std::isdigit(static_cast<unsigned char>(name.back())))) {
        name.pop_back();
    }
    return name;
}

template <typename Key>
std::vector<std::pair<unsigned, Key>> Sorted(const std::map<Key, unsigned>& counts) {
    std::vector<std::pair<unsigned, Key>> out;
    for (const auto& [key, n] : counts) {
        out.emplace_back(n, key);
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
    return out;
}

void Report(const Sample* all, unsigned count, double seconds) {
    const std::uint64_t image = guest_cpu_image_base();
    std::map<std::string, unsigned> modules, threads, other;
    std::map<std::string, std::map<std::string, unsigned>> by_thread;
    std::map<std::uint64_t, unsigned> game, own;
    std::map<std::uint32_t, std::string> names;
    for (unsigned i = 0; i < count; ++i) {
        const Sample& s = all[i];
        std::string module = "the game";
        if (s.in_game) {
            ++game[s.pc - image];
        } else {
            Dl_info info{};
            const bool known = dladdr(reinterpret_cast<void*>(s.pc), &info) && info.dli_fname;
            const char* slash = known ? std::strrchr(info.dli_fname, '/') : nullptr;
            module = known ? (slash ? slash + 1 : info.dli_fname) : "?";
            const std::uint64_t offset = known ? s.pc - reinterpret_cast<std::uint64_t>(info.dli_fbase) : s.pc;
            if (module == "libbbgpu.so") {
                ++own[offset >> 7]; // 128 bytes
            } else {
                char where[160];
                if (known && info.dli_sname) {
                    std::snprintf(where, sizeof(where), "%s:%s", module.c_str(), info.dli_sname);
                } else {
                    std::snprintf(where, sizeof(where), "%s+0x%llx", module.c_str(), static_cast<unsigned long long>(offset & ~0xffull));
                }
                ++other[where];
            }
        }
        auto [name, fresh] = names.try_emplace(s.tid);
        if (fresh) {
            name->second = ThreadName(s.tid);
        }
        ++modules[module];
        ++threads[name->second];
        ++by_thread[name->second][module];
    }
    const auto percent = [&](unsigned n) { return 100.0 * n / count; };
    std::string line;
    char text[200];
    const auto add = [&](const char* format, auto... values) {
        std::snprintf(text, sizeof(text), format, values...);
        line += text;
    };
    const auto say = [&] {
        std::printf("%s\n", line.c_str());
        line.clear();
    };
    add("CPU sample: %u in %.1f s (every 4 ms of CPU time);", count, seconds);
    for (const auto& [n, module] : Sorted(modules)) {
        if (percent(n) >= 0.5) add(" %s %.1f%%", module.c_str(), percent(n));
    }
    say();
    line = "CPU sample, threads:";
    int shown = 0;
    for (const auto& [n, name] : Sorted(threads)) {
        if (percent(n) < 0.8 || ++shown > 24) break;
        add(" %s %.1f%% (", name.c_str(), percent(n));
        int parts = 0;
        for (const auto& [m, module] : Sorted(by_thread[name])) {
            if (++parts > 4) break;
            add("%s%s %.0f", parts > 1 ? ", " : "", module.c_str(), 100.0 * m / n);
        }
        line += ")";
    }
    say();
    line = "CPU sample, the game's functions (samples):";
    shown = 0;
    for (const auto& [n, at] : Sorted(game)) {
        if (n < 2 || ++shown > 120) break;
        add(" +0x%llx %u", static_cast<unsigned long long>(at), n);
    }
    say();
    line = "CPU sample, libbbgpu.so by 128 bytes (samples):";
    for (const auto& [n, at] : Sorted(own)) {
        add(" %llx %u", static_cast<unsigned long long>(at << 7), n);
    }
    say();
    line = "CPU sample, elsewhere (samples):";
    shown = 0;
    for (const auto& [n, where] : Sorted(other)) {
        if (n < 2 || ++shown > 80) break;
        add(" %s %u", where.c_str(), n);
    }
    say();
    std::fflush(stdout);
}

void Run() {
    pthread_setname_np(pthread_self(), "bb:CpuSample");
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    struct sigaction action {};
    action.sa_sigaction = &Take;
    // On the thread's own stack, not on its alternate one (SA_ONSTACK): while the write-fault handler leaves
    // (fault_leave, src/probe.c) the alternate stack is set again and still holds the frame it returns to.
    action.sa_flags = SA_SIGINFO | SA_RESTART;
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGPROF, &action, nullptr) != 0) {
        return;
    }
    for (const int at : {150, 450}) {
        std::this_thread::sleep_until(start + std::chrono::seconds(at));
        const auto all = std::make_unique<Sample[]>(Most);
        used.store(0, std::memory_order_relaxed);
        samples.store(all.get(), std::memory_order_release);
        const auto begin = Clock::now();
        itimerval every{};
        every.it_interval.tv_usec = every.it_value.tv_usec = 4000;
        if (setitimer(ITIMER_PROF, &every, nullptr) != 0) {
            samples.store(nullptr);
            std::printf("CPU sample: none (%s)\n", std::strerror(errno));
            return;
        }
        std::this_thread::sleep_for(std::chrono::seconds(Seconds));
        const itimerval off{};
        setitimer(ITIMER_PROF, &off, nullptr);
        const double seconds = std::chrono::duration<double>(Clock::now() - begin).count();
        // The last signal may still be on its way: the samples stay until it is over.
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        samples.store(nullptr, std::memory_order_release);
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        if (const unsigned count = std::min(used.load(), Most)) {
            Report(all.get(), count, seconds);
        } else {
            std::printf("CPU sample: nothing came\n");
        }
    }
}
} // namespace

void FrameSubmitted() {
    static const bool started = [] {
        // Not while playing online: a signal can end a wait for the network early.
        const char *env = std::getenv("BB_CPU_SAMPLE"), *online = std::getenv("BB_ONLINE");
        if ((env && env[0] == '0') || (online && online[0] == '1')) {
            return false;
        }
        std::thread(Run).detach();
        return true;
    }();
    static_cast<void>(started);
}
} // namespace BbCpuSample
