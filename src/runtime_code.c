// SPDX-License-Identifier: GPL-2.0-or-later
/* Great-One (from our Dark Souls 3 build in Bonfire): the code of the game (libbbaot.so, over 100 MB) and of what draws it, in memory
 * of the process's own.
 *
 * A library's code is mapped from its file. When memory is short Android drops such pages first (with its swap space full they are
 * about all it can drop), and the thread that runs into one waits for the storage. With Dark Souls 3 on the S25 Ultra that was a few
 * hundred pages a second while playing, and once 2417 of them together: the game stood still for 1.1 s in the middle of a fight.
 *
 * So the code is copied once, at start, into anonymous memory, and that memory takes the file's place at the same addresses:
 * nothing that points into the library changes. Asked for in 2 MiB pages, which cost the CPU fewer address translations
 * than 4 KiB ones (the kernel gives them if it has them). The file's own pages are then given back.
 *
 * The switch is one mremap over the old mapping: under the kernel's lock of the address space, so a thread that is running this
 * code goes on where it was, in the same bytes. Anything unexpected before that leaves the library as it was, with a line
 * in the log.
 *
 * BB_CODE_KEEP=0: off. BB_CODE_HUGE=0: 4 KiB pages. */
#define _GNU_SOURCE
#include "runtime.h"

#ifndef __linux__
void runtime_code_keep(const char *const *names) { (void)names; }
#else

#include <errno.h>
#include <fcntl.h>
#include <link.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <time.h>
#include <unistd.h>

#ifndef MADV_POPULATE_READ
#define MADV_POPULATE_READ 22
#endif
#ifndef PR_SET_VMA
#define PR_SET_VMA 0x53564d41
#define PR_SET_VMA_ANON_NAME 0
#endif

enum { HUGE_PAGE = 2 * 1024 * 1024, MAX_SEGMENTS = 16 };
/* The kernel may have to move other memory out of the way for each 2 MiB page: past this it is asked for no more of them. */
static const double huge_budget_ms = 1500;

typedef struct { char path[512]; uintptr_t start, end; } CodeSegment;
typedef struct { const char *const *names; CodeSegment found[MAX_SEGMENTS]; int count; uintptr_t page; } CodeSearch;

static double code_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static int code_segments(struct dl_phdr_info *info, size_t size, void *data) {
    (void)size;
    CodeSearch *search = data;
    const char *path = info->dlpi_name ? info->dlpi_name : "", *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    int wanted = 0;
    for (const char *const *name = search->names; *name; ++name) wanted |= **name && !strcmp(base, *name);
    if (!wanted) return 0;
    for (int i = 0; i < info->dlpi_phnum && search->count < MAX_SEGMENTS; ++i) {
        const ElfW(Phdr) *p = &info->dlpi_phdr[i];
        if (p->p_type != PT_LOAD || !(p->p_flags & PF_X) || !(p->p_flags & PF_R) || (p->p_flags & PF_W) || !p->p_filesz ||
            p->p_memsz != p->p_filesz)
            continue;
        CodeSegment *s = &search->found[search->count++];
        snprintf(s->path, sizeof(s->path), "%s", path);
        s->start = (info->dlpi_addr + p->p_vaddr) & ~(search->page - 1);
        s->end = (info->dlpi_addr + p->p_vaddr + p->p_filesz + search->page - 1) & ~(search->page - 1);
    }
    return 0;
}

/* [start, end) is one mapping (or several in a row, `single` 0), readable and executable and not writable; `file`: of a file, whose
 * offset at `start` is given, else of none. */
static int code_mapped(uintptr_t start, uintptr_t end, int single, int file, uint64_t *offset) {
    FILE *maps = fopen("/proc/self/maps", "re");
    if (!maps) return 0;
    char line[768];
    uintptr_t at = start;
    while (at < end && fgets(line, sizeof(line), maps)) {
        unsigned long lo, hi, off, inode;
        char perms[8] = "";
        if (sscanf(line, "%lx-%lx %7s %lx %*s %lu", &lo, &hi, perms, &off, &inode) != 5 || hi <= at) continue;
        if (lo > at || strncmp(perms, "r-xp", 4) || !inode == !!file || (single && (lo > start || hi < end))) break;
        if (at == start && offset) *offset = off + (start - lo);
        at = hi;
    }
    fclose(maps);
    return at >= end;
}

/* How much of [start, end) is in 2 MiB pages, in KiB (for the log). */
static unsigned long code_huge_kib(uintptr_t start, uintptr_t end) {
    FILE *smaps = fopen("/proc/self/smaps", "re");
    if (!smaps) return 0;
    char line[768];
    unsigned long total = 0;
    int inside = 0;
    while (fgets(line, sizeof(line), smaps)) {
        unsigned long lo, hi, kib;
        if (sscanf(line, "%lx-%lx ", &lo, &hi) == 2) {
            if (lo >= end) break;
            inside = hi > start;
        } else if (inside && sscanf(line, "AnonHugePages: %lu kB", &kib) == 1) {
            total += kib;
        }
    }
    fclose(smaps);
    return total;
}

/* One segment: a copy in memory of our own, at its addresses. NULL, or what stopped it (the segment is as it was then). */
static const char *code_keep(const CodeSegment *s, int huge, unsigned long *huge_kib) {
    const size_t length = s->end - s->start;
    uint64_t offset = 0;
    if (!code_mapped(s->start, s->end, 0, 1, &offset)) return "its code is not mapped from its file, readable and executable";
    /* As far into a 2 MiB page as the original: only then can one take the other's place. */
    unsigned char *const area = mmap(NULL, length + HUGE_PAGE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (area == MAP_FAILED) return "no address space for a copy";
    unsigned char *const copy = area + ((s->start - (uintptr_t)area) & (HUGE_PAGE - 1));
    if (copy > area) munmap(area, (size_t)(copy - area));
    munmap(copy + length, (size_t)(area + length + HUGE_PAGE - (copy + length)));
    prctl(PR_SET_VMA, PR_SET_VMA_ANON_NAME, (unsigned long)copy, length, "bb-code"); /* for a memory map; no matter if it fails */
    if (!huge || madvise(copy, length, MADV_HUGEPAGE)) huge = 0;
    const double start = code_ms();
    for (size_t at = 0; at < length;) {
        /* up to the copy's next 2 MiB border */
        size_t part = HUGE_PAGE - (((uintptr_t)copy + at) & (HUGE_PAGE - 1));
        if (part > length - at) part = length - at;
        madvise((void *)(s->start + at), part, MADV_POPULATE_READ);
        memcpy(copy + at, (const void *)(s->start + at), part);
        at += part;
        if (huge && code_ms() - start > huge_budget_ms) {
            madvise(copy, length, MADV_NOHUGEPAGE);
            huge = 0;
        }
    }
    __builtin___clear_cache((char *)copy, (char *)copy + length);
    const char *why = NULL;
    /* The mremap needs one mapping: it takes the old one away before it looks. */
    if (mprotect(copy, length, PROT_READ | PROT_EXEC)) why = "the system allows no code in memory of our own";
    else if (!code_mapped((uintptr_t)copy, (uintptr_t)copy + length, 1, 0, NULL)) why = "the copy is not one mapping";
    else if (memcmp(copy, (const void *)s->start, length)) why = "the copy differs";
    else if (mremap(copy, length, length, MREMAP_MAYMOVE | MREMAP_FIXED, (void *)s->start) == MAP_FAILED) why = "the system refused to put it in place";
    if (why) {
        const int error = errno;
        munmap(copy, length);
        errno = error;
        return why;
    }
    __builtin___clear_cache((char *)s->start, (char *)s->end);
    *huge_kib = code_huge_kib(s->start, s->end);
    const int fd = open(s->path, O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        posix_fadvise(fd, (off_t)offset, (off_t)length, POSIX_FADV_DONTNEED);
        close(fd);
    }
    return NULL;
}

void runtime_code_keep(const char *const *names) {
    const char *keep = getenv("BB_CODE_KEEP"), *huge = getenv("BB_CODE_HUGE");
    if (keep && *keep == '0') return;
    CodeSearch *search = calloc(1, sizeof(*search));
    if (!search) return;
    search->names = names;
    search->page = (uintptr_t)sysconf(_SC_PAGESIZE);
    dl_iterate_phdr(code_segments, search);
    for (int i = 0; i < search->count; ++i) {
        const CodeSegment *s = &search->found[i];
        const char *base = strrchr(s->path, '/');
        base = base ? base + 1 : s->path;
        const double start = code_ms();
        unsigned long huge_kib = 0;
        errno = 0;
        const char *why = code_keep(s, !(huge && *huge == '0'), &huge_kib);
        if (why) printf("Code in memory: %s stays mapped from its file: %s (%s)\n", base, why, strerror(errno));
        else printf("Code in memory: %s: %.1f MiB, %.1f of them in 2 MiB pages, %.0f ms\n", base, (double)(s->end - s->start) / 1048576,
                    (double)huge_kib / 1024, code_ms() - start);
    }
    fflush(stdout);
    free(search);
}
#endif
