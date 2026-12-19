/*
 CCCC: Comprehensiev C Compensation Compiler

 Copyright (C) 2025 George Watson

 This program is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/


// The VM heap allocator (src/core/heap_alloc.c) against a shadow model: random
// allocations, frees and resizes never overlap, keep their contents, find
// interior pointers, and coalesce back to one block. The heap's bytes are
// overwritten throughout, because the allocator must keep nothing in them.

#include "bytecode.h"
#include "vm_runtime.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HEAP_BYTES (4u << 20)
#define SLOTS 2000

static int failed = 0;

#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        if (!(cond)) {                                                         \
            fprintf(stderr, "FAIL: " __VA_ARGS__);                             \
            fputc('\n', stderr);                                               \
            failed = 1;                                                        \
            return;                                                            \
        }                                                                      \
    } while (0)

typedef struct {
    char  *p;
    size_t n;
    size_t align;
    int    live;
} Slot;

static uint32_t rng_state = 12345;
static uint32_t rnd(void) {
    rng_state = rng_state * 1664525u + 1013904223u;
    return rng_state >> 8;
}

static void fill(Slot *s, int id) {
    memset(s->p, 0x40 + id % 64, s->n);
}

static int intact(Slot *s, int id) {
    for (size_t i = 0; i < s->n; i++)
        if ((unsigned char)s->p[i] != 0x40 + id % 64)
            return 0;
    return 1;
}

static void churn(char *heap) {
    HeapAlloc *a = heap_alloc_create(heap, HEAP_BYTES);
    CHECK(a, "create");
    static Slot slots[SLOTS];
    memset(slots, 0, sizeof slots);
    // One byte per 16-byte granule: which slot's block owns it.
    static short owner[HEAP_BYTES / 16];
    memset(owner, 0, sizeof owner);
    size_t   aligns[] = {16, 16, 16, 32, 64, 256, 4096};
    for (int op = 0; op < 60000; op++) {
        int   id = (int)(rnd() % SLOTS);
        Slot *s  = &slots[id];
        if (op % 97 == 0) {
            // Everything outside the live blocks is garbage.
            for (size_t g = 0; g < HEAP_BYTES / 16; g++)
                if (!owner[g])
                    memset(heap + g * 16, 0xFF, 16);
        }
        if (!s->live) {
            size_t n = 1 + rnd() % (rnd() % 8 == 0 ? 20000 : 300);
            size_t al = aligns[rnd() % 7];
            char *p  = heap_alloc_alloc(a, n, al, ALLOC_KIND_USER, 0);
            if (!p)
                continue;
            HeapBlockInfo info;
            CHECK(heap_alloc_find(a, p, &info) && info.base == p &&
                      info.requested == n && info.size > n,
                  "find after alloc");
            CHECK(((uintptr_t)p & (al - 1)) == 0, "alignment %zu", al);
            for (size_t g = (size_t)(p - heap) / 16;
                 g < (size_t)(p - heap + info.size) / 16; g++) {
                CHECK(!owner[g], "granule %zu handed out twice", g);
                owner[g] = (short)(id + 1);
            }
            *s = (Slot){p, n, al, 1};
            fill(s, id);
        } else if (rnd() % 4 == 0) {
            size_t n = 1 + rnd() % 400;
            CHECK(intact(s, id), "slot %d damaged before resize", id);
            if (heap_alloc_resize(a, s->p, n)) {
                s->n = n < s->n ? n : s->n;
                fill(s, id);
                s->n = n;
                fill(s, id);
            }
        } else {
            CHECK(intact(s, id), "slot %d damaged", id);
            HeapBlockInfo info;
            char         *mid = s->p + s->n / 2;
            CHECK(heap_alloc_find(a, mid, &info) && info.base == s->p,
                  "interior pointer found the wrong block");
            for (size_t g = (size_t)(s->p - heap) / 16;
                 g < (size_t)(s->p - heap + info.size) / 16; g++)
                owner[g] = 0;
            CHECK(heap_alloc_free(a, s->p), "free");
            CHECK(!heap_alloc_free(a, s->p), "second free accepted");
            CHECK(!heap_alloc_find(a, s->p, &info), "freed block still found");
            s->live = 0;
        }
    }
    for (int id = 0; id < SLOTS; id++)
        if (slots[id].live) {
            CHECK(intact(&slots[id], id), "slot %d damaged at the end", id);
            CHECK(heap_alloc_free(a, slots[id].p), "final free");
        }
    char *whole = heap_alloc_alloc(a, HEAP_BYTES - 16, 16, ALLOC_KIND_USER, 0);
    CHECK(whole == heap, "freed blocks did not coalesce into one");
    heap_alloc_destroy(a);
}

static void reject(char *heap) {
    HeapAlloc *a = heap_alloc_create(heap, HEAP_BYTES);
    CHECK(a, "create");
    char *p = heap_alloc_alloc(a, 100, 16, ALLOC_KIND_USER, 0);
    CHECK(p, "alloc");
    CHECK(!heap_alloc_free(a, p + 16), "a pointer inside a block was freed");
    CHECK(!heap_alloc_alloc(a, HEAP_BYTES, 16, ALLOC_KIND_USER, 0),
          "an allocation larger than the heap succeeded");
    CHECK(!heap_alloc_alloc(a, 0, 16, ALLOC_KIND_USER, 0), "zero bytes");
    HeapBlockInfo info;
    CHECK(heap_alloc_find(a, p + 100, &info) && info.base == p,
          "the byte after the request is not inside the block");
    CHECK(!heap_alloc_resize(a, p, 100000), "resize past the block");
    heap_alloc_destroy(a);
}

typedef struct {
    int    n;
    char  *bases[8];
    size_t requested[8];
    int    canaries;
} Seen;

static void see(const HeapBlockInfo *b, void *user) {
    Seen *s = user;
    if (s->n < 8) {
        s->bases[s->n]     = b->base;
        s->requested[s->n] = b->requested;
    }
    s->n++;
    s->canaries += b->canary;
}

// heap_alloc_each visits live blocks lowest address first; the canary mark
// follows a block through find and is gone once the block is freed.
static void each(char *heap) {
    HeapAlloc *a = heap_alloc_create(heap, HEAP_BYTES);
    CHECK(a, "create");
    char *p = heap_alloc_alloc(a, 10, 16, 0, 0);
    char *q = heap_alloc_alloc(a, 40, 16, 0, 0);
    char *r = heap_alloc_alloc(a, 7, 16, 0, 0);
    CHECK(p && q && r, "alloc");
    heap_alloc_set_canary(a, q, true);

    Seen seen = {0};
    heap_alloc_each(a, see, &seen);
    CHECK(seen.n == 3 && seen.bases[0] == p && seen.bases[1] == q &&
              seen.bases[2] == r && seen.requested[1] == 40 &&
              seen.canaries == 1,
          "each: %d blocks, %d canaries", seen.n, seen.canaries);

    HeapBlockInfo info;
    CHECK(heap_alloc_find(a, q + 5, &info) && info.canary, "find sees canary");
    heap_alloc_free(a, q);
    seen = (Seen){0};
    heap_alloc_each(a, see, &seen);
    CHECK(seen.n == 2 && seen.canaries == 0, "freed block is not visited");
    q = heap_alloc_alloc(a, 40, 16, 0, 0);
    CHECK(heap_alloc_find(a, q, &info) && !info.canary,
          "a reused block starts without a canary mark");
    heap_alloc_destroy(a);
}

// A block marked freed stays found (and out of reuse) until it is really freed;
// a reused block starts unmarked.
static void freed_mark(char *heap) {
    HeapAlloc *a = heap_alloc_create(heap, HEAP_BYTES);
    char      *p = heap_alloc_alloc(a, 64, 16, 0, 0);
    char      *q = heap_alloc_alloc(a, 64, 16, 0, 0);
    HeapBlockInfo info;
    CHECK(p && q && heap_alloc_find(a, p, &info) && !info.freed, "fresh");
    heap_alloc_set_freed(a, p);
    CHECK(heap_alloc_find(a, p + 8, &info) && info.freed, "marked freed");
    char *r = heap_alloc_alloc(a, 64, 16, 0, 0);
    CHECK(r != p && r != q, "a marked block is not handed out again");
    heap_alloc_free(a, p);
    p = heap_alloc_alloc(a, 64, 16, 0, 0);
    CHECK(heap_alloc_find(a, p, &info) && !info.freed,
          "a reused block starts unmarked");
    heap_alloc_destroy(a);
}

int main(void) {
    char *heap = aligned_alloc(4096, HEAP_BYTES);
    if (!heap)
        return 2;
    churn(heap);
    reject(heap);
    each(heap);
    freed_mark(heap);
    free(heap);
    if (!failed)
        printf("PASS: heap_alloc\n");
    return failed;
}
