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

#include "bytecode.h"
#include "vm_runtime.h"
#include <stdint.h>

// The VM heap allocator: two-level segregated fit (the TLSF scheme of Masmano
// et al.) with splitting and coalescing. All bookkeeping lives in host memory,
// never in the heap itself, so guest code that overruns or writes through a
// freed pointer can corrupt only guest data, and a freed block's bytes are
// never touched.
//
// The heap is divided into 16-byte granules. A block is a run of granules and
// has a record. `rec_at[g]` names the record of the live block starting at
// granule g, and `starts` has a bit per such granule, so a pointer inside a
// block finds it by scanning back to the nearest set bit.
// TODO(#293): an interior-pointer lookup scans the bitmap back to the block start,
// linear in the block's size in 64-granule words; a summary level makes it
// constant if lookups of pointers into huge blocks become hot.

#define GRAN        16
#define SL_BITS     5
#define SL_COUNT    (1 << SL_BITS)
#define FL_COUNT    28
#define REC_NONE    0

typedef struct {
    uint32_t  gran, ngran;
    uint32_t  prev, next;   // physical neighbours
    uint32_t  fprev, fnext; // free list
    uint8_t   free;
    uint8_t   kind;
    uint8_t   canary; // a rear canary follows the requested bytes
    uint8_t   freed;  // released by the program, held back from reuse
    uint8_t   comptime; // compile-time code or a value made for it
    size_t    requested;
    long long pc;
} HeapRec;

struct HeapAlloc {
    char     *base;
    uint32_t  total; // granules
    HeapRec  *recs;
    uint32_t  nrecs, caprecs;
    uint32_t  spare; // recycled record ids, chained through .next
    uint32_t *rec_at;
    uint64_t *starts;
    uint32_t  fl_bitmap;
    uint32_t  sl_bitmap[FL_COUNT];
    uint32_t  head[FL_COUNT][SL_COUNT];
};

static inline int ilog2(uint32_t x) {
    return 31 - __builtin_clz(x);
}

static void mapping(uint32_t n, int *fl, int *sl) {
    if (n < SL_COUNT) {
        *fl = 0;
        *sl = (int)n;
        return;
    }
    int f = ilog2(n);
    *sl   = (int)(n >> (f - SL_BITS)) - SL_COUNT;
    *fl   = f - SL_BITS + 1;
}

// The class whose every block is at least n granules.
static void mapping_search(uint32_t n, int *fl, int *sl) {
    if (n >= SL_COUNT)
        n += (1u << (ilog2(n) - SL_BITS)) - 1;
    mapping(n, fl, sl);
}

static bool recs_ensure(HeapAlloc *a, uint32_t extra) {
    if (a->nrecs + extra <= a->caprecs)
        return true;
    uint32_t cap = a->caprecs ? a->caprecs * 2 : 64;
    while (cap < a->nrecs + extra)
        cap *= 2;
    HeapRec *p = realloc(a->recs, (size_t)cap * sizeof(HeapRec));
    if (!p)
        return false;
    a->recs    = p;
    a->caprecs = cap;
    return true;
}

// Callers have made room with recs_ensure.
static uint32_t rec_new(HeapAlloc *a) {
    uint32_t id;
    if (a->spare) {
        id       = a->spare;
        a->spare = a->recs[id].next;
    } else {
        id = a->nrecs++;
    }
    a->recs[id] = (HeapRec){0};
    return id;
}

static void rec_drop(HeapAlloc *a, uint32_t id) {
    a->recs[id].next = a->spare;
    a->spare         = id;
}

static void free_insert(HeapAlloc *a, uint32_t id) {
    HeapRec *r = &a->recs[id];
    int      fl, sl;
    mapping(r->ngran, &fl, &sl);
    r->free  = 1;
    r->fprev = REC_NONE;
    r->fnext = a->head[fl][sl];
    if (r->fnext)
        a->recs[r->fnext].fprev = id;
    a->head[fl][sl] = id;
    a->sl_bitmap[fl] |= 1u << sl;
    a->fl_bitmap |= 1u << fl;
}

static void free_remove(HeapAlloc *a, uint32_t id) {
    HeapRec *r = &a->recs[id];
    int      fl, sl;
    mapping(r->ngran, &fl, &sl);
    if (r->fprev)
        a->recs[r->fprev].fnext = r->fnext;
    else
        a->head[fl][sl] = r->fnext;
    if (r->fnext)
        a->recs[r->fnext].fprev = r->fprev;
    if (!a->head[fl][sl]) {
        a->sl_bitmap[fl] &= ~(1u << sl);
        if (!a->sl_bitmap[fl])
            a->fl_bitmap &= ~(1u << fl);
    }
    r->free = 0;
}

// A free block of at least n granules, or REC_NONE.
static uint32_t free_find(HeapAlloc *a, uint32_t n) {
    int fl, sl;
    mapping_search(n, &fl, &sl);
    if (fl >= FL_COUNT)
        return REC_NONE;
    uint32_t sl_map = a->sl_bitmap[fl] & (~0u << sl);
    if (!sl_map) {
        uint32_t fl_map = fl + 1 < 32 ? a->fl_bitmap & (~0u << (fl + 1)) : 0;
        if (!fl_map)
            return REC_NONE;
        fl     = __builtin_ctz(fl_map);
        sl_map = a->sl_bitmap[fl];
    }
    sl = __builtin_ctz(sl_map);
    return a->head[fl][sl];
}

static void start_set(HeapAlloc *a, uint32_t g, bool on) {
    if (on)
        a->starts[g >> 6] |= 1ull << (g & 63);
    else
        a->starts[g >> 6] &= ~(1ull << (g & 63));
}

HeapAlloc *heap_alloc_create(char *base, size_t bytes) {
    size_t gran = bytes / GRAN;
    if (!gran || gran > UINT32_MAX - 1)
        return NULL;
    HeapAlloc *a = calloc(1, sizeof(*a));
    if (!a)
        return NULL;
    a->base   = base;
    a->total  = (uint32_t)gran;
    a->rec_at = calloc(gran, sizeof(uint32_t));
    a->starts = calloc(gran / 64 + 1, sizeof(uint64_t));
    if (!a->rec_at || !a->starts || !recs_ensure(a, 2)) {
        heap_alloc_destroy(a);
        return NULL;
    }
    a->nrecs = 1; // id 0 is "none"
    uint32_t id = rec_new(a);
    a->recs[id].gran  = 0;
    a->recs[id].ngran = a->total;
    free_insert(a, id);
    return a;
}

void heap_alloc_destroy(HeapAlloc *a) {
    if (!a)
        return;
    free(a->recs);
    free(a->rec_at);
    free(a->starts);
    free(a);
}

void *heap_alloc_alloc(HeapAlloc *a, size_t bytes, size_t align, int kind,
                       long long pc) {
    if (!bytes || bytes >= (size_t)a->total * GRAN)
        return NULL;
    // One byte beyond the request stays inside the block, so a pointer one
    // past the end is not the start of the next block.
    uint32_t need  = (uint32_t)((bytes + GRAN) / GRAN);
    uint32_t ag    = align > GRAN ? (uint32_t)(align / GRAN) : 1;
    uint64_t seek  = (uint64_t)need + ag - 1;
    if (seek > a->total || !recs_ensure(a, 2))
        return NULL;
    uint32_t id = free_find(a, (uint32_t)seek);
    if (!id)
        return NULL;
    free_remove(a, id);

    uint32_t start = (a->recs[id].gran + ag - 1) / ag * ag;
    uint32_t lead  = start - a->recs[id].gran;
    if (lead) {
        uint32_t l = rec_new(a);
        HeapRec *b = &a->recs[id];
        HeapRec *r = &a->recs[l];
        r->gran    = b->gran;
        r->ngran   = lead;
        r->prev    = b->prev;
        r->next    = id;
        if (b->prev)
            a->recs[b->prev].next = l;
        b->prev  = l;
        b->gran  = start;
        b->ngran -= lead;
        free_insert(a, l);
    }
    if (a->recs[id].ngran > need) {
        uint32_t t = rec_new(a);
        HeapRec *b = &a->recs[id];
        HeapRec *r = &a->recs[t];
        r->gran    = b->gran + need;
        r->ngran   = b->ngran - need;
        r->prev    = id;
        r->next    = b->next;
        if (b->next)
            a->recs[b->next].prev = t;
        b->next  = t;
        b->ngran = need;
        free_insert(a, t);
    }
    HeapRec *b   = &a->recs[id];
    b->requested = bytes;
    b->kind      = (uint8_t)kind;
    b->canary    = 0;
    b->freed     = 0;
    b->comptime  = 0;
    b->pc        = pc;
    a->rec_at[b->gran] = id;
    start_set(a, b->gran, true);
    return a->base + (size_t)b->gran * GRAN;
}

static uint32_t live_at(HeapAlloc *a, const void *p) {
    ptrdiff_t off = (const char *)p - a->base;
    if (off < 0 || off % GRAN || (size_t)off / GRAN >= a->total)
        return REC_NONE;
    return a->rec_at[off / GRAN];
}

bool heap_alloc_free(HeapAlloc *a, void *p) {
    uint32_t id = live_at(a, p);
    if (!id)
        return false;
    a->rec_at[a->recs[id].gran] = REC_NONE;
    start_set(a, a->recs[id].gran, false);

    uint32_t prev = a->recs[id].prev;
    if (prev && a->recs[prev].free) {
        free_remove(a, prev);
        a->recs[prev].ngran += a->recs[id].ngran;
        a->recs[prev].next = a->recs[id].next;
        if (a->recs[id].next)
            a->recs[a->recs[id].next].prev = prev;
        rec_drop(a, id);
        id = prev;
    }
    uint32_t next = a->recs[id].next;
    if (next && a->recs[next].free) {
        free_remove(a, next);
        a->recs[id].ngran += a->recs[next].ngran;
        a->recs[id].next = a->recs[next].next;
        if (a->recs[next].next)
            a->recs[a->recs[next].next].prev = id;
        rec_drop(a, next);
    }
    free_insert(a, id);
    return true;
}

bool heap_alloc_find(HeapAlloc *a, const void *p, HeapBlockInfo *out) {
    ptrdiff_t off = (const char *)p - a->base;
    if (off < 0 || (size_t)off / GRAN >= a->total)
        return false;
    uint32_t g = (uint32_t)((size_t)off / GRAN);
    uint32_t w = g >> 6;
    unsigned b = g & 63;
    uint64_t m = a->starts[w] & (b == 63 ? ~0ull : (1ull << (b + 1)) - 1);
    while (!m) {
        if (!w)
            return false;
        m = a->starts[--w];
    }
    uint32_t s  = (w << 6) + (uint32_t)(63 - __builtin_clzll(m));
    HeapRec *r  = &a->recs[a->rec_at[s]];
    size_t   sz = (size_t)r->ngran * GRAN;
    size_t   o  = (size_t)off - (size_t)s * GRAN;
    if (o >= sz)
        return false;
    out->base      = a->base + (size_t)s * GRAN;
    out->size      = sz;
    out->requested = r->requested;
    out->kind      = r->kind;
    out->canary    = r->canary;
    out->freed     = r->freed;
    out->comptime  = r->comptime;
    out->pc        = r->pc;
    return true;
}

void heap_alloc_set_canary(HeapAlloc *a, void *p, bool on) {
    uint32_t id = live_at(a, p);
    if (id)
        a->recs[id].canary = on;
}

void heap_alloc_set_freed(HeapAlloc *a, void *p) {
    uint32_t id = live_at(a, p);
    if (id)
        a->recs[id].freed = 1;
}

void heap_alloc_set_comptime(HeapAlloc *a, void *p) {
    uint32_t id = live_at(a, p);
    if (id)
        a->recs[id].comptime = 1;
}

void heap_alloc_each(HeapAlloc *a,
                     void (*fn)(const HeapBlockInfo *, void *), void *user) {
    for (size_t w = 0; w <= a->total / 64; w++) {
        for (uint64_t m = a->starts[w]; m; m &= m - 1) {
            uint32_t g = (uint32_t)(w << 6) + (uint32_t)__builtin_ctzll(m);
            HeapRec *r = &a->recs[a->rec_at[g]];
            HeapBlockInfo info = {.base      = a->base + (size_t)g * GRAN,
                                  .size      = (size_t)r->ngran * GRAN,
                                  .requested = r->requested,
                                  .kind      = r->kind,
                                  .canary    = r->canary,
                                  .freed     = r->freed,
                                  .comptime  = r->comptime,
                                  .pc        = r->pc};
            fn(&info, user);
        }
    }
}

bool heap_alloc_resize(HeapAlloc *a, void *p, size_t bytes) {
    uint32_t id = live_at(a, p);
    if (!id || !bytes || bytes >= (size_t)a->recs[id].ngran * GRAN)
        return false;
    a->recs[id].requested = bytes;
    return true;
}
