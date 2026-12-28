// SPDX-License-Identifier: GPL-2.0-or-later
/* Great-One (from our Dark Souls 3 build in Bonfire): what the game's main thread runs, frame by frame, recorded from a thread
 * beside it ("bb:MainRec").
 *
 * With Dark Souls 3 on the S25 Ultra most of the abrupt drops were frames in which the game's own main thread took two to three
 * times its usual time, and nothing in the log said in what. This says it: one line for each drop the log names (the "Hitch"
 * lines, gpu/shim/bbport_hitch.h), and every minute the functions a frame that came late spent more in than a frame in time. A
 * function that takes much of every frame by itself is a wait that turns in place: heat for nothing.
 *
 * The main thread is only looked at: no signal, no stop, nothing in its code. Its recompiled code keeps the game's stack pointer in
 * memory and pushes the game's return addresses, so its stack, read from outside, holds the chain of calls it is in (as BB_GUEST_PROF
 * does, which turns off the fast lane of the calls into the system). It is read every 8 ms, and every millisecond once a
 * frame is late. How long it ran, waited for a CPU and slept in between is the kernel's count (/proc/self/task/<tid>/schedstat).
 *
 * Addresses in the lines are offsets in the game's image, of the function; a call of the system has its name. BB_MAINREC=0: off. */
#define _GNU_SOURCE
#include "runtime.h"
#include "guest_cpu.h"

#ifndef __linux__
void runtime_mainrec_start(const unsigned char *image, uint64_t image_size) { (void)image; (void)image_size; }
#else

#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

/* libbbcpu.so may be one without it (build_nosso_apk.sh takes the original project's): there is no recorder then, and the game
 * starts all the same. A name the linker cannot find would keep the whole program from starting. */
int guest_cpu_watch(GuestWatch *watch) __attribute__((weak));

enum {
    STEP_MS = 8,          /* between two looks */
    LATE_STEP_MS = 1,     /* ... at a late frame, */
    LATE_FOR_MS = 250,    /* ... for so long at most (then it is a load), */
    IDLE_STEP_MS = 100,   /* ... and with no frame for 5 s (the game is paused) */
    SAMPLES = 2048,       /* kept: seconds */
    DEPTH = 24,           /* frames of a chain kept */
    STACK_WORDS = 4096,   /* of the game's stack read, 8 bytes each */
    FRAMES = 64,          /* frames submitted that this thread has not seen yet, at most */
    FUNCTIONS = 8192,     /* in the minute's tables, a power of two */
    SITES = 16384,        /* calls looked at already, a power of two */
    PAGE_BITS = 12,
    THREADS = 160,
    BUSY = 6              /* other threads named for a drop */
};

typedef struct {
    uint64_t t;            /* CLOCK_MONOTONIC, ns */
    uint64_t run, wait;    /* since the sample before: on a CPU, runnable without one */
    uint32_t major, minor; /* ... page faults */
    uint32_t user, system; /* ... clock ticks */
    uint32_t mhz;          /* of the CPU it was last on, 0: not read */
    uint8_t cpu, depth;
    uint32_t chain[DEPTH]; /* functions, the running one first */
} Sample;

typedef struct { uint64_t start, end; int drop; } Frame;
typedef struct { uint32_t function; uint64_t self[2], total[2]; } Row; /* ns: [0] in frames in time, [1] in late ones */
typedef struct { int tid; uint64_t run, wait; } Busy;
/* A place in the image a stack held: the function it is in when it is where a call returns to (0: it is not), and what is called
 * there (0: through a pointer). */
typedef struct { uint32_t place, function, callee; } Site;

typedef struct {
    const unsigned char *image;
    uint64_t image_size;
    GuestWatch watch;
    int tid, schedstat, stat, clock[2];
    /* written by the thread that submits the frames */
    Frame frames[FRAMES];
    _Atomic uint64_t frames_in;
    _Atomic uint64_t last_frame, period;
    /* this thread's */
    uint64_t frames_out;
    Sample *samples;
    uint64_t taken, counted;           /* samples since the start; up to which one the frames have had theirs */
    uint32_t *first_function; /* of each 4 KiB of the image */
    Site *sites;
    uint64_t last_run, last_wait;
    uint32_t last_major, last_minor, last_user, last_system;
    int primed;
    Row *rows;
    uint32_t rows_used;
    struct { uint64_t frames, wall, run, wait, major, minor, user, system, mhz, mhz_run; } sum[2];
    uint64_t minute;
    Busy before[THREADS];
    int before_count;
    uint64_t before_t;
} Recorder;

static Recorder *recorder;

static uint64_t mainrec_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}

/* The function a place in the image is in: its start, or 0. */
static uint32_t function_of(const Recorder *r, uint64_t place) {
    if (place >= r->image_size) return 0;
    uint64_t lo = r->first_function[place >> PAGE_BITS], hi = r->first_function[(place >> PAGE_BITS) + 1];
    while (lo < hi) { /* the first one that starts after it */
        const uint64_t mid = (lo + hi) / 2;
        if (r->watch.funcs[mid][0] <= place) lo = mid + 1;
        else hi = mid;
    }
    return lo && place < r->watch.funcs[lo - 1][1] ? r->watch.funcs[lo - 1][0] : 0;
}

/* The function a call instruction before `place` calls: 1 with its start (0: through a pointer), or 0: there is no call there. */
static int call_before(const Recorder *r, uint64_t place, uint32_t *callee) {
    const unsigned char *c = r->image + place;
    int32_t relative;
    if (c[-5] == 0xE8) {
        memcpy(&relative, c - 4, 4);
        uint64_t target = place + (uint64_t)(int64_t)relative;
        if (target && target + 8 < r->image_size && function_of(r, target) == target) {
            for (int jumps = 0; jumps < 4 && r->image[target] == 0xE9; ++jumps) { /* a function that only jumps on to another */
                memcpy(&relative, r->image + target + 1, 4);
                const uint64_t next = target + 5 + (uint64_t)(int64_t)relative;
                if (!next || next + 8 >= r->image_size || function_of(r, next) != next) break;
                target = next;
            }
            *callee = (uint32_t)target;
            return 1;
        }
    }
    *callee = 0;
    for (unsigned length = 2; length <= 8; ++length) { /* FF /2: through a register or memory */
        const unsigned char *q = c - length;
        const unsigned i = (q[0] & 0xF0) == 0x40 ? 1 : 0; /* REX */
        if (q[i] != 0xFF) continue;
        const unsigned m = q[i + 1], mod = m >> 6, rm = m & 7;
        if (((m >> 3) & 7) != 2) continue;
        unsigned n = i + 2;
        if (mod != 3 && rm == 4) {
            const unsigned base = q[i + 2] & 7;
            n += 1;
            if (mod == 0 && base == 5) n += 4;
        } else if (mod == 0 && rm == 5) {
            n += 4;
        }
        n += mod == 1 ? 1 : mod == 2 ? 4 : 0;
        if (n == length) return 1;
    }
    return 0;
}

/* What a word of the stack is: a call's return address (its Site), or NULL. Each place is looked at in the game's code once: that
 * code is never run here, and most of it is out of memory. */
static const Site *site_of(Recorder *r, uint64_t value) {
    const uint64_t place = value - (uint64_t)(uintptr_t)r->image;
    if (place < 16 || place >= r->image_size) return NULL;
    Site *site = &r->sites[(uint32_t)place * 0x9E3779B1u >> 18];
    if (site->place != place) {
        site->place = (uint32_t)place;
        site->function = function_of(r, place);
        if (site->function == place) site->function = 0; /* a pointer to a function */
        if (site->function && !call_before(r, place, &site->callee)) site->function = 0;
    }
    return site->function ? site : NULL;
}

/* The functions the thread is in, from its stack as it stands (`words` from its stack pointer on) and `rip`, where its last return
 * or call through a pointer went to; the running one first. `returned`: the last call is over (its return address still lies under
 * the stack pointer), so `rip` is in the function that runs. Return addresses of calls long over lie in the stack too: a frame's own
 * is the first one whose call goes to the function above it (or through a pointer, which may go anywhere). */
static unsigned call_chain(Recorder *r, const uint64_t *stack, size_t words, uint64_t rip, int returned, uint32_t *chain) {
    static Site calls[STACK_WORDS]; /* this thread's alone */
    unsigned depth = 0, count = 0, at = 0;
    const Site *site = words && !returned ? site_of(r, stack[0]) : NULL;
    const int called = site != NULL;
    for (size_t i = 0; i < words; ++i)
        if ((site = site_of(r, stack[i]))) calls[count++] = *site;
    uint32_t current;
    if (called) { /* just called: the callee runs, and has called nothing yet */
        const uint64_t to = rip - (uint64_t)(uintptr_t)r->image; /* a call through a pointer goes through here */
        const uint32_t callee = calls[0].callee ? calls[0].callee : to && to < r->image_size && function_of(r, to) == to ? (uint32_t)to : 0;
        if (callee) chain[depth++] = callee;
        chain[depth++] = current = calls[0].function;
        at = 1;
    } else {
        current = function_of(r, rip - (uint64_t)(uintptr_t)r->image);
        if (current) chain[depth++] = current;
    }
    while (depth < DEPTH && at < count) {
        unsigned found = at;
        while (found < count && calls[found].callee && current && calls[found].callee != current) ++found;
        if (found == count) found = at; /* entered another way: whoever is next on the stack */
        chain[depth++] = current = calls[found].function;
        at = found + 1;
    }
    return depth;
}

static uint64_t number_at(const char **at) {
    while (**at && !isdigit((unsigned char)**at)) ++*at;
    char *end = NULL;
    const uint64_t value = strtoull(*at, &end, 10);
    *at = end ? end : *at;
    return value;
}

static int read_at(int fd, char *text, size_t size) {
    const ssize_t n = fd >= 0 ? pread(fd, text, size - 1, 0) : -1;
    if (n <= 0) return 0;
    text[n] = 0;
    return 1;
}

static void take_sample(Recorder *r, uint64_t now, int late) {
    Sample *s = &r->samples[r->taken % SAMPLES];
    memset(s, 0, sizeof(*s));
    s->t = now;
    char text[512];
    if (!read_at(r->schedstat, text, sizeof(text))) return;
    const char *at = text;
    const uint64_t run = number_at(&at), wait = number_at(&at);
    uint32_t major = r->last_major, minor = r->last_minor, user = r->last_user, system = r->last_system;
    if (read_at(r->stat, text, sizeof(text)) && (at = strrchr(text, ')'))) {
        at += 1; /* state ppid pgrp session tty tpgid flags minflt cminflt majflt cmajflt utime stime ... */
        for (int field = 3; field <= 39 && *at; ++field) {
            while (*at == ' ') ++at;
            const char *word = at;
            while (*at && *at != ' ') ++at;
            const uint32_t value = (uint32_t)strtoull(word, NULL, 10);
            if (field == 10) minor = value;
            else if (field == 12) major = value;
            else if (field == 14) user = value;
            else if (field == 15) system = value;
            else if (field == 39) s->cpu = (uint8_t)value;
        }
    }
    if (late || r->taken % 4 == 0) {
        if (read_at(r->clock[s->cpu >= 6], text, sizeof(text))) s->mhz = (uint32_t)(strtoul(text, NULL, 10) / 1000);
    }
    if (r->primed) {
        s->run = run - r->last_run;
        s->wait = wait - r->last_wait;
        s->major = major - r->last_major;
        s->minor = minor - r->last_minor;
        s->user = user - r->last_user;
        s->system = system - r->last_system;
    }
    r->primed = 1;
    r->last_run = run; r->last_wait = wait; r->last_major = major; r->last_minor = minor; r->last_user = user; r->last_system = system;
    const uint64_t rsp = __atomic_load_n(r->watch.rsp, __ATOMIC_RELAXED), rip = __atomic_load_n(r->watch.rip, __ATOMIC_RELAXED);
    static uint64_t stack[STACK_WORDS]; /* this thread's alone */
    size_t words = 0;
    int returned = 0;
    if (!(rsp & 7) && rsp < r->watch.stack_top && r->watch.stack_top - rsp < r->watch.stack_size) {
        words = (r->watch.stack_top - rsp) / 8;
        if (words > STACK_WORDS) words = STACK_WORDS;
        const volatile uint64_t *from = (const volatile uint64_t *)(uintptr_t)rsp; /* the thread goes on writing it */
        for (size_t i = 0; i < words; ++i) stack[i] = from[i];
        returned = from[-1] == rip;
    }
    s->depth = (uint8_t)call_chain(r, stack, words, rip, returned, s->chain);
    ++r->taken;
}

/* ------------------------------------------------------------------------------------------------ text ---- */
typedef struct { char text[2400]; size_t used; } Line;
__attribute__((format(printf, 2, 3))) static void add(Line *line, const char *format, ...) {
    if (line->used >= sizeof(line->text) - 1) return;
    va_list args;
    va_start(args, format);
    const int n = vsnprintf(line->text + line->used, sizeof(line->text) - line->used, format, args);
    va_end(args);
    if (n > 0) line->used += (size_t)n < sizeof(line->text) - line->used ? (size_t)n : sizeof(line->text) - line->used - 1;
}
/* A function's name for the log: +offset, or the system function when it is only the jump to one (FF 25: through the table the
 * loader fills). */
static void add_function(const Recorder *r, Line *line, uint32_t function) {
    const char *name = NULL;
    if (function && function + 6u < r->image_size && r->image[function] == 0xFF && r->image[function + 1] == 0x25) {
        static struct { uint32_t function; const char *name; } known[256]; /* this thread's alone; the loader's table is long */
        const uint32_t at = function * 0x9E3779B1u >> 24;
        if (known[at].function != function) {
            int32_t relative;
            memcpy(&relative, r->image + function + 2, 4);
            known[at].function = function;
            known[at].name = runtime_import_at(function + 6 + (uint64_t)(int64_t)relative);
        }
        name = known[at].name;
    }
    if (name) add(line, "%.40s", name);
    else if (function) add(line, "+%x", function);
    else add(line, "?");
}

/* ------------------------------------------------------------------------------------------- the minute ---- */
static Row *row_of(Recorder *r, uint32_t function) {
    if (!function) return NULL;
    for (uint32_t i = 0, at = function * 0x9E3779B1u >> 19; i < FUNCTIONS; ++i, at = (at + 1) % FUNCTIONS) {
        Row *row = &r->rows[at % FUNCTIONS];
        if (row->function == function) return row;
        if (!row->function) {
            if (r->rows_used >= FUNCTIONS * 3 / 4) return NULL;
            ++r->rows_used;
            row->function = function;
            return row;
        }
    }
    return NULL;
}

typedef struct { uint32_t function; double ms, other; } Entry;
static int entry_order(const void *a, const void *b) {
    const double x = ((const Entry *)a)->ms, y = ((const Entry *)b)->ms;
    return x < y ? 1 : x > y ? -1 : 0;
}
static void add_top(const Recorder *r, Line *line, Entry *entries, int count, int most, double least, int other) {
    qsort(entries, (size_t)count, sizeof(*entries), entry_order);
    for (int i = 0; i < count && i < most && entries[i].ms >= least; ++i) {
        add(line, i ? ", " : " ");
        add_function(r, line, entries[i].function);
        if (other) add(line, " +%.1f (%.1f)", entries[i].ms, entries[i].other);
        else add(line, " %.1f", entries[i].ms);
    }
}

static void say_minute(Recorder *r) {
    static const char *const kinds[2] = {"in time", "late"};
    for (int kind = 0; kind < 2; ++kind) {
        const double frames = (double)r->sum[kind].frames;
        if (!frames) continue;
        const uint64_t ticks = r->sum[kind].user + r->sum[kind].system;
        printf("Main thread, %.0f frames %s: %.1f ms each, ran %.1f (%.0f%% of it in the kernel), waited %.2f for a CPU; at %.0f MHz; "
               "page faults %.2f major, %.0f minor\n", frames, kinds[kind], (double)r->sum[kind].wall / frames / 1e6,
               (double)r->sum[kind].run / frames / 1e6, ticks ? 100.0 * (double)r->sum[kind].system / (double)ticks : 0.0,
               (double)r->sum[kind].wait / frames / 1e6,
               r->sum[kind].mhz_run ? (double)r->sum[kind].mhz / (double)r->sum[kind].mhz_run : 0.0,
               (double)r->sum[kind].major / frames, (double)r->sum[kind].minor / frames);
    }
    static Entry entries[FUNCTIONS];
    if (r->sum[0].frames >= 100) {
        const double in_time = (double)r->sum[0].frames * 1e6, late = (double)r->sum[1].frames * 1e6;
        for (int self = 0; self < 2; ++self) {
            int n = 0;
            for (int i = 0; i < FUNCTIONS; ++i)
                if (r->rows[i].function)
                    entries[n++] = (Entry){r->rows[i].function, (double)(self ? r->rows[i].self : r->rows[i].total)[0] / in_time, 0};
            Line line = {.used = 0};
            add(&line, "Main thread, ms of a frame in time, %s:", self ? "in the function itself" : "with what it calls");
            add_top(r, &line, entries, n, self ? 24 : 40, self ? 0.1 : 0.3, 0);
            printf("%s\n", line.text);
        }
        if (r->sum[1].frames >= 2) {
            for (int self = 0; self < 2; ++self) {
                int n = 0;
                for (int i = 0; i < FUNCTIONS; ++i) {
                    if (!r->rows[i].function) continue;
                    const uint64_t *ns = self ? r->rows[i].self : r->rows[i].total;
                    entries[n++] = (Entry){r->rows[i].function, (double)ns[1] / late - (double)ns[0] / in_time, (double)ns[0] / in_time};
                }
                Line line = {.used = 0};
                add(&line, "Main thread, ms more in a late frame (in one in time), %s:", self ? "in the function itself" : "with what it calls");
                add_top(r, &line, entries, n, self ? 24 : 40, 0.5, 1);
                printf("%s\n", line.text);
            }
        }
    }
    fflush(stdout);
    memset(r->rows, 0, FUNCTIONS * sizeof(Row));
    memset(r->sum, 0, sizeof(r->sum));
    r->rows_used = 0;
}

/* --------------------------------------------------------------------------------------------- a drop ---- */
/* The way down where most of the time went, from the outermost function, until less than a tenth of it is left together. */
static void add_path(const Recorder *r, Line *line, uint64_t first, uint64_t end, uint64_t run) {
    uint32_t path[DEPTH];
    unsigned level = 0;
    for (; level < DEPTH; ++level) {
        struct { uint32_t function; uint64_t ns; } next[24];
        int n = 0;
        for (uint64_t i = first; i < end; ++i) {
            const Sample *s = &r->samples[i % SAMPLES];
            if (s->depth <= level) continue;
            unsigned k = 0;
            while (k < level && s->chain[s->depth - 1 - k] == path[k]) ++k;
            if (k < level) continue;
            const uint32_t function = s->chain[s->depth - 1 - level];
            int at = 0;
            while (at < n && next[at].function != function) ++at;
            if (at == n) {
                if (n == (int)(sizeof(next) / sizeof(*next))) continue;
                next[n].function = function;
                next[n++].ns = 0;
            }
            next[at].ns += s->run;
        }
        int best = -1;
        for (int i = 0; i < n; ++i)
            if (best < 0 || next[i].ns > next[best].ns) best = i;
        if (best < 0 || next[best].ns * 10 < run) break;
        path[level] = next[best].function;
        add(line, level ? " > " : " ");
        add_function(r, line, path[level]);
        add(line, " %.0f", (double)next[best].ns / 1e6);
    }
}

static int read_threads(Busy *into, int main_tid) {
    DIR *tasks = opendir("/proc/self/task");
    if (!tasks) return 0;
    const int own_tid = (int)syscall(SYS_gettid);
    int n = 0;
    struct dirent *entry;
    while (n < THREADS && (entry = readdir(tasks))) {
        const int tid = atoi(entry->d_name);
        if (tid <= 0 || tid == main_tid || tid == own_tid) continue;
        char path[64], text[512];
        snprintf(path, sizeof(path), "/proc/self/task/%d/schedstat", tid);
        const int fd = open(path, O_RDONLY | O_CLOEXEC);
        const int ok = read_at(fd, text, sizeof(text));
        if (fd >= 0) close(fd);
        if (!ok) continue;
        const char *at = text;
        into[n].tid = tid;
        into[n].run = number_at(&at);
        into[n++].wait = number_at(&at);
    }
    closedir(tasks);
    return n;
}

static void add_busy_threads(Recorder *r, Line *line, uint64_t now) {
    static Busy after[THREADS];
    const int n = read_threads(after, r->tid);
    const double span = (double)(now - r->before_t);
    int named = 0;
    for (; named < BUSY; ++named) {
        int best = -1;
        uint64_t most = 0;
        for (int i = 0; i < n; ++i) {
            if (!after[i].tid) continue;
            for (int k = 0; k < r->before_count; ++k)
                if (r->before[k].tid == after[i].tid) {
                    const uint64_t busy = after[i].run - r->before[k].run + (after[i].wait - r->before[k].wait);
                    if (busy > most) { most = busy; best = i; }
                }
        }
        if (best < 0 || (double)most < 0.1 * span) break;
        char path[64], name[32] = "";
        snprintf(path, sizeof(path), "/proc/self/task/%d/comm", after[best].tid);
        const int fd = open(path, O_RDONLY | O_CLOEXEC);
        read_at(fd, name, sizeof(name));
        if (fd >= 0) close(fd);
        name[strcspn(name, "\n")] = 0;
        add(line, "%s%s %.0f%%", named ? ", " : "", name, 100.0 * (double)most / span);
        after[best].tid = 0;
    }
    if (!named) add(line, "none");
}

static void say_drop(Recorder *r, const Frame *frame, uint64_t first, uint64_t end, uint64_t now) {
    uint64_t run = 0, wait = 0, major = 0, minor = 0, mhz = 0, mhz_run = 0;
    unsigned cpus[16] = {0};
    Entry self[64];
    int selfs = 0;
    for (uint64_t i = first; i < end; ++i) {
        const Sample *s = &r->samples[i % SAMPLES];
        run += s->run; wait += s->wait; major += s->major; minor += s->minor;
        ++cpus[s->cpu & 15];
        if (s->mhz) { mhz += s->mhz * (s->run + 1); mhz_run += s->run + 1; }
        const uint32_t function = s->depth ? s->chain[0] : 0;
        int at = 0;
        while (at < selfs && self[at].function != function) ++at;
        if (at == selfs) {
            if (selfs == (int)(sizeof(self) / sizeof(*self))) continue;
            self[selfs++] = (Entry){function, 0, 0};
        }
        self[at].ms += (double)s->run / 1e6;
    }
    Line line = {.used = 0};
    add(&line, "  main thread in it: %.1f ms, ran %.1f, waited %.1f for a CPU; CPU", (double)(frame->end - frame->start) / 1e6,
        (double)run / 1e6, (double)wait / 1e6);
    for (int i = 0; i < 16; ++i)
        if (cpus[i]) add(&line, " %d", i);
    add(&line, " at %.0f MHz; page faults %llu major, %llu minor; where, ms:", mhz_run ? (double)mhz / (double)mhz_run : 0.0,
        (unsigned long long)major, (unsigned long long)minor);
    add_path(r, &line, first, end, run);
    add(&line, "; in the function itself:");
    add_top(r, &line, self, selfs, 10, 1.0, 0);
    if (r->before_count) {
        add(&line, "; other threads busy from %.0f ms on: ", (double)(r->before_t - frame->start) / 1e6);
        add_busy_threads(r, &line, now);
    }
    printf("%s\n", line.text);
    fflush(stdout);
}

/* The frames submitted since: each one's samples go to the minute's tables, and a drop gets its line. */
static void count_frames(Recorder *r, uint64_t now) {
    const uint64_t in = atomic_load_explicit(&r->frames_in, memory_order_acquire);
    if (in - r->frames_out > FRAMES) r->frames_out = in - FRAMES;
    for (; r->frames_out < in; ++r->frames_out) {
        const Frame frame = r->frames[r->frames_out % FRAMES];
        if (r->taken - r->counted > SAMPLES) r->counted = r->taken - SAMPLES;
        while (r->counted < r->taken && r->samples[r->counted % SAMPLES].t <= frame.start) ++r->counted;
        uint64_t end = r->counted;
        while (end < r->taken && r->samples[end % SAMPLES].t <= frame.end) ++end;
        const uint64_t length = frame.end - frame.start, period = atomic_load_explicit(&r->period, memory_order_relaxed);
        if (length < 1000000000u && period) {
            const int late = length > period + period / 4;
            r->sum[late].frames += 1;
            r->sum[late].wall += length;
            for (uint64_t i = r->counted; i < end; ++i) {
                const Sample *s = &r->samples[i % SAMPLES];
                r->sum[late].run += s->run; r->sum[late].wait += s->wait; r->sum[late].major += s->major; r->sum[late].minor += s->minor;
                r->sum[late].user += s->user; r->sum[late].system += s->system;
                if (s->mhz) { r->sum[late].mhz += (uint64_t)s->mhz * (s->run / 1000 + 1); r->sum[late].mhz_run += s->run / 1000 + 1; }
                for (unsigned k = 0; k < s->depth; ++k) {
                    unsigned before = 0;
                    while (before < k && s->chain[before] != s->chain[k]) ++before;
                    Row *row = before == k ? row_of(r, s->chain[k]) : NULL; /* a function in the chain twice counts once */
                    if (!row) continue;
                    row->total[late] += s->run;
                    if (!k) row->self[late] += s->run;
                }
            }
            if (frame.drop) say_drop(r, &frame, r->counted, end, now);
        }
        r->counted = end;
        r->before_count = 0;
    }
}

static void *recorder_main(void *arg) {
    Recorder *r = arg;
    pthread_setname_np(pthread_self(), "bb:MainRec");
    struct timespec next;
    clock_gettime(CLOCK_MONOTONIC, &next);
    r->minute = mainrec_ns();
    for (;;) {
        uint64_t now = mainrec_ns();
        const uint64_t last = atomic_load_explicit(&r->last_frame, memory_order_acquire);
        const uint64_t period = atomic_load_explicit(&r->period, memory_order_relaxed);
        const uint64_t since = last && now > last ? now - last : 0;
        const int late = period && since > period + period / 10 && since < (uint64_t)LATE_FOR_MS * 1000000u;
        take_sample(r, now, late);
        count_frames(r, now);
        if (late && !r->before_count && atomic_load_explicit(&r->last_frame, memory_order_relaxed) == last) {
            r->before_t = mainrec_ns();
            r->before_count = read_threads(r->before, r->tid);
        }
        if (now - r->minute >= 60000000000u) {
            r->minute = now;
            say_minute(r);
        }
        const int idle = !last || since > 5000000000u;
        const long step = (late ? LATE_STEP_MS : idle ? IDLE_STEP_MS : STEP_MS) * 1000000L;
        next.tv_nsec += step;
        if (next.tv_nsec >= 1000000000L) { next.tv_nsec -= 1000000000L; ++next.tv_sec; }
        now = mainrec_ns();
        if ((uint64_t)next.tv_sec * 1000000000u + (uint64_t)next.tv_nsec <= now) clock_gettime(CLOCK_MONOTONIC, &next); /* behind: no rush */
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
    }
    return NULL;
}

void runtime_mainrec_start(const unsigned char *image, uint64_t image_size) {
    const char *on = getenv("BB_MAINREC");
    if (recorder || (on && *on == '0')) return;
    Recorder *r = calloc(1, sizeof(*r));
    if (!r) return;
    const uint64_t pages = (image_size >> PAGE_BITS) + 2;
    r->samples = calloc(SAMPLES, sizeof(Sample));
    r->rows = calloc(FUNCTIONS, sizeof(Row));
    r->sites = calloc(SITES, sizeof(Site));
    r->first_function = calloc(pages, sizeof(uint32_t));
    if (!r->samples || !r->rows || !r->sites || !r->first_function || !guest_cpu_watch || !guest_cpu_watch(&r->watch) || !r->watch.func_count) {
        printf("Main thread recorder: off (the game's stack cannot be followed here)\n");
        free(r->samples);
        free(r->rows);
        free(r->sites);
        free(r->first_function);
        free(r);
        return;
    }
    r->image = image;
    r->image_size = image_size;
    /* of a page: the first function that starts in it or after it */
    for (uint64_t page = 0, f = 0; page < pages; ++page) {
        while (f < r->watch.func_count && r->watch.funcs[f][0] < page << PAGE_BITS) ++f;
        r->first_function[page] = (uint32_t)f;
    }
    r->tid = (int)syscall(SYS_gettid);
    char path[64];
    snprintf(path, sizeof(path), "/proc/self/task/%d/schedstat", r->tid);
    r->schedstat = open(path, O_RDONLY | O_CLOEXEC);
    snprintf(path, sizeof(path), "/proc/self/task/%d/stat", r->tid);
    r->stat = open(path, O_RDONLY | O_CLOEXEC);
    r->clock[0] = open("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq", O_RDONLY | O_CLOEXEC);
    r->clock[1] = open("/sys/devices/system/cpu/cpu6/cpufreq/scaling_cur_freq", O_RDONLY | O_CLOEXEC);
    __atomic_store_n(&recorder, r, __ATOMIC_RELEASE);
    pthread_t thread;
    if (pthread_create(&thread, NULL, recorder_main, r)) return;
    pthread_detach(thread);
    printf("Main thread recorder: on: its calls are read from outside every %d ms, every %d ms in a late frame (BB_MAINREC=0: off)\n",
           STEP_MS, LATE_STEP_MS);
}

/* Called by the GPU library for each frame submitted (gpu/shim/bbport_hitch.cpp): it lasted from `start` to `end`; `drop`: the log has a
 * line for it. */
void runtime_mainrec_frame(uint64_t start, uint64_t end, uint64_t period, int drop) {
    Recorder *r = __atomic_load_n(&recorder, __ATOMIC_ACQUIRE);
    if (!r) return;
    const uint64_t in = atomic_load_explicit(&r->frames_in, memory_order_relaxed);
    r->frames[in % FRAMES] = (Frame){start, end, drop};
    atomic_store_explicit(&r->period, period, memory_order_relaxed);
    atomic_store_explicit(&r->frames_in, in + 1, memory_order_release);
    atomic_store_explicit(&r->last_frame, end, memory_order_release);
}
#endif
