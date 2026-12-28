/* A library's code moved into memory of the process's own while other threads run it (src/runtime_code.c). Linux:
 *   cc -std=gnu11 -O1 -shared -fPIC -Wl,-z,separate-code tests/code_keep_lib.c -o libcodekeep.so
 *   cc -std=gnu11 -O2 -UNDEBUG -Isrc tests/test_code_keep.c src/runtime_code.c -ldl -lpthread -o code-keep-test && ./code-keep-test
 * (BB_CODE_HUGE=0 as well; BB_CODE_KEEP=0: it stays mapped from its file) */
#define _GNU_SOURCE
#include "runtime.h"

#include <assert.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef uint32_t (*Function)(uint32_t);
static const Function *table;
static unsigned count;
static uint32_t *expected;
static atomic_int stop;
static atomic_long calls;

static uint32_t run(unsigned i) { return table[i](i * 77u + 5u); }
static void *runner(void *seed) {
    unsigned i = (unsigned)(uintptr_t)seed;
    long n = 0;
    for (; !atomic_load_explicit(&stop, memory_order_relaxed); ++n) {
        i = i * 1103515245u + 12345u;
        const unsigned at = (i >> 8) % count;
        assert(run(at) == expected[at]);
    }
    atomic_fetch_add(&calls, n);
    return NULL;
}
/* Whether the mapping that holds `address` is a file's. */
static int of_a_file(uintptr_t address) {
    FILE *maps = fopen("/proc/self/maps", "r");
    char line[512];
    int file = -1;
    while (maps && fgets(line, sizeof(line), maps)) {
        unsigned long lo, hi, inode;
        char perms[8];
        if (sscanf(line, "%lx-%lx %7s %*x %*s %lu", &lo, &hi, perms, &inode) == 4 && address >= lo && address < hi) {
            assert(!strncmp(perms, "r-xp", 4));
            file = inode != 0;
        }
    }
    if (maps) fclose(maps);
    return file;
}

int main(void) {
    void *library = dlopen("./libcodekeep.so", RTLD_NOW);
    if (!library) { fprintf(stderr, "%s\n", dlerror()); return 1; }
    table = dlsym(library, "code_table");
    count = *(const unsigned *)dlsym(library, "code_count");
    expected = malloc(count * sizeof(*expected));
    for (unsigned i = 0; i < count; ++i) expected[i] = run(i);
    const uintptr_t place = (uintptr_t)table[count / 2];
    assert(of_a_file(place) == 1);
    pthread_t threads[4];
    for (int i = 0; i < 4; ++i) assert(!pthread_create(&threads[i], NULL, runner, (void *)(uintptr_t)(i + 1)));
    usleep(20000);
    const char *const names[] = {"", "not-loaded.so", "libcodekeep.so", NULL};
    runtime_code_keep(names);
    const char *keep = getenv("BB_CODE_KEEP");
    assert(of_a_file(place) == (keep && *keep == '0'));
    runtime_code_keep(names); /* once more: it is no file's any more, and stays as it is */
    usleep(100000);
    atomic_store(&stop, 1);
    for (int i = 0; i < 4; ++i) assert(!pthread_join(threads[i], NULL));
    assert(dlsym(library, "code_table") == (const void *)table && (uintptr_t)table[count / 2] == place);
    for (unsigned i = 0; i < count; ++i) assert(run(i) == expected[i]);
    printf("code keep: ok (%ld calls meanwhile)\n", atomic_load(&calls));
    return 0;
}
