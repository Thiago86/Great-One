/* Great-One: the recorder of the game's main thread (src/runtime_mainrec.c) against a thread that plays one: an image with functions
 * that call each other, a stack that holds the return addresses, and a stack pointer that moves all the time. Checks that a late
 * frame's line names what the thread was in, that nothing outside the stack and the image is ever read (both lie between pages
 * without any rights), and that garbage in the stack and in the stack pointer does no harm.
 *
 * gcc -std=gnu11 -O1 -g -fsanitize=address,undefined -Isrc tests/test_mainrec.c src/runtime_mainrec.c -lpthread -o /tmp/t && /tmp/t */
#define _GNU_SOURCE
#include "guest_cpu.h"
#include "runtime.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

enum { PAGE = 4096, IMAGE = 64 * PAGE, STACK = 16 * PAGE };
static unsigned char *image;
static uint64_t *stack_low, *stack_top;
static uint64_t rsp, rip;
/* outer calls middle, middle calls slow and quick (and wait, through a pointer); wait is a jump to a function of the system */
enum { OUTER = 0x1000, MIDDLE = 0x5000, SLOW = 0x9000, QUICK = 0xd000, WAIT = 0x11000, TABLE = 0x3f000 };
static const uint32_t funcs[][4] = {{OUTER, OUTER + 0x800, 0, 1}, {MIDDLE, MIDDLE + 0x800, 1, 1}, {SLOW, SLOW + 0x100, 2, 1},
                                    {QUICK, QUICK + 0x100, 3, 1}, {WAIT, WAIT + 6, 4, 1}};

int guest_cpu_watch(GuestWatch *watch) {
    *watch = (GuestWatch){.rsp = &rsp, .rip = &rip, .stack_top = (uintptr_t)stack_top, .stack_size = STACK, .funcs = funcs, .func_count = 5};
    return 1;
}
const char *runtime_import_at(uint64_t target) { return target == TABLE ? "sceKernelWaitSema" : NULL; }

static uint64_t now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}
static void set(uint64_t *where, uint64_t value) { __atomic_store_n(where, value, __ATOMIC_RELAXED); }
static uint32_t put_call(uint32_t at, uint32_t to) { /* the address it returns to */
    const int32_t relative = (int32_t)to - (int32_t)(at + 5);
    image[at] = 0xE8;
    memcpy(image + at + 1, &relative, 4);
    return at + 5;
}
/* The recompiled code: the return address goes to the stack, the callee runs, the return leaves `rip` where it came from. */
static void call(uint32_t returns_to) {
    const uint64_t to = (uint64_t)(uintptr_t)image + returns_to;
    *(volatile uint64_t *)(uintptr_t)(rsp - 8) = to;
    set(&rsp, rsp - 8);
}
static void back(void) {
    const uint64_t to = *(volatile uint64_t *)(uintptr_t)rsp;
    set(&rsp, rsp + 8);
    set(&rip, to);
}
static void work(double ms) {
    const uint64_t end = now_ns() + (uint64_t)(ms * 1e6);
    volatile double x = 1;
    while (now_ns() < end)
        for (int i = 0; i < 200; ++i) x = x * 1.0000001;
}
static void *between_guards(size_t size) {
    unsigned char *p = mmap(NULL, size + 2 * PAGE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    assert(p != MAP_FAILED);
    assert(mprotect(p + PAGE, size, PROT_READ | PROT_WRITE) == 0);
    return p + PAGE;
}

int main(void) {
    image = between_guards(IMAGE);
    stack_low = between_guards(STACK);
    stack_top = stack_low + STACK / 8;
    memset(image, 0x90, IMAGE);
    const uint32_t in_outer = put_call(OUTER + 0x40, MIDDLE), slow = put_call(MIDDLE + 0x80, SLOW), quick = put_call(MIDDLE + 0x90, QUICK);
    const uint32_t wait = MIDDLE + 0xa3; /* FF 15: a call through a pointer, 6 bytes */
    memcpy(image + wait - 6, "\xff\x15\x00\x00\x00\x00", 6);
    const int32_t table = TABLE - (WAIT + 6);
    memcpy(image + WAIT, "\xff\x25", 2);
    memcpy(image + WAIT + 2, &table, 4);

    char path[] = "/tmp/test_mainrec-XXXXXX";
    const int log = mkstemp(path);
    assert(log >= 0);
    fflush(stdout);
    const int out = dup(1);
    dup2(log, 1);

    rsp = (uint64_t)(uintptr_t)(stack_top - 32);
    for (uint64_t *w = stack_top - 32; w < stack_top; ++w) *w = 0;
    runtime_mainrec_start(image, IMAGE);
    const uint64_t period = 33333333;
    uint64_t start = now_ns();
    for (int frame = 0; frame < 60; ++frame) {
        const int late = frame % 20 == 19;
        call(in_outer);
        call(slow); set(&rip, (uint64_t)(uintptr_t)image + SLOW); work(late ? 60 : 12); back();
        call(quick); work(4); back();
        call(wait); set(&rip, (uint64_t)(uintptr_t)image + WAIT);
        while (now_ns() < start + period) usleep(500);
        back();
        back();
        const uint64_t end = now_ns();
        runtime_mainrec_frame(start, end, period, late);
        start = end;
    }
    usleep(50000);
    /* Garbage: any value in the stack, the pointer anywhere, as torn or stale as it likes. */
    srand(7);
    for (uint64_t *w = stack_low; w < stack_top; ++w)
        *w = rand() % 3 ? (uint64_t)(uintptr_t)image + (uint64_t)(rand() % (IMAGE + 4096)) - 64 : ((uint64_t)rand() << 32) ^ (uint64_t)rand();
    const uint64_t low = (uint64_t)(uintptr_t)stack_low, top = (uint64_t)(uintptr_t)stack_top;
    const uint64_t edges[] = {low, low + 8, low + 1, top, top - 8, top - 4, top + 8, low - 8, 0, 8, UINT64_MAX, UINT64_MAX - 7, low + STACK / 2};
    const uint64_t until = now_ns() + 3000000000u;
    for (unsigned i = 0; now_ns() < until; ++i) {
        set(&rsp, i % 3 ? low + (uint64_t)(rand() % STACK) : edges[(unsigned)rand() % (sizeof(edges) / sizeof(*edges))]);
        set(&rip, (uint64_t)(uintptr_t)image + (uint64_t)(rand() % (2 * IMAGE)) - 4096);
        usleep(300);
        if (i % 40 == 0) {
            const uint64_t end = now_ns();
            runtime_mainrec_frame(start, end, i % 400 ? 5000000 : period, i % 200 == 0);
            start = end;
        }
    }
    fflush(stdout);
    dup2(out, 1);
    static char text[1 << 20];
    lseek(log, 0, SEEK_SET);
    const ssize_t n = read(log, text, sizeof(text) - 1);
    assert(n > 0);
    text[n] = 0;
    unlink(path);
    if (!strstr(text, "Main thread recorder: on")) { fputs(text, stderr); return 1; }
    int lines = 0;
    for (char *line = strstr(text, "  main thread in it:"); line && lines < 3; line = strstr(line + 1, "  main thread in it:"), ++lines) {
        char *const end = strchr(line, '\n');
        *end = 0;
        printf("%s\n", line);
        double ms = 0, ran = 0;
        assert(sscanf(line, "  main thread in it: %lf ms, ran %lf,", &ms, &ran) == 2);
        assert(ms > 55 && ran > 40); /* the machine that runs the test may be busy */
        assert(strstr(line, "where, ms: +1000 ") && strstr(line, " > +5000 ") && strstr(line, " > +9000 "));
        const char *self = strstr(line, "in the function itself:");
        assert(self && strstr(self, "+9000 ") && (!strstr(self, "+d000 ") || strstr(self, "+9000 ") < strstr(self, "+d000 ")));
        *end = '\n';
    }
    assert(lines == 3);
    printf("the recorder of the main thread: ok\n");
    return 0;
}
