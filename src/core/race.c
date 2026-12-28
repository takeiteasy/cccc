/*
 CCCC: JIT compiler for C
 Data race detection for -fthread-safety.
*/

#include "race.h"
#include "common.h"
#include "debug.h"
#include "lang.h"
#include "vm_runtime.h"

#include <pthread.h>
#if defined(__APPLE__)
#include <malloc/malloc.h>
#define host_block_size(p) malloc_size(p)
#else
#include <malloc.h>
#define host_block_size(p) malloc_usable_size(p)
#endif

enum {
    GRANULE         = 8,
    PAGE_GRANULES   = 64,
    PAGE_BYTES      = GRANULE * PAGE_GRANULES,
    CELL_ACCESSES   = 4,
    COVERS          = 8,
    // Slots of ended threads are reused only past this many, since an access
    // by the old owner counts as the new one's.
    SLOTS_BEFORE_REUSE = 64,
    MAX_SLOTS          = UINT16_MAX,
};

typedef struct {
    uint32_t *at; // by slot; anything past `len` is 0
    int       len;
} Clock;

typedef struct {
    uint32_t pc;
    uint32_t time; // the thread's own clock
    uint16_t slot;
    uint8_t  bytes; // which bytes of the granule; 0 marks an unused entry
    uint8_t  kind;
} Access;

typedef struct SyncObject {
    const void        *addr;
    Clock              clock;
    struct SyncObject *next;
} SyncObject;

typedef struct {
    uintptr_t   base;
    SyncObject *objects;
    Access      cells[PAGE_GRANULES][CELL_ACCESSES];
} Page;

// Accesses to come that RACECHK or RACEATOM has already checked.
typedef struct {
    const char *addr;
    size_t      size;
    int         left;
} Covered;

typedef struct {
    // Each _Atomic struct argument is copied only once the call runs.
    Covered  covered[COVERS];
    unsigned next_covered;
    int      covers; // in all of them
    Clock    clock;
    Clock    pending;  // from relaxed loads, for a later acquire fence
    Clock    released; // at the last release fence, for later relaxed stores
    int      number;   // as reports name it; 0 is main
    uint32_t started;  // own clock when `number` took the slot
    bool     ended;
} Slot;

typedef struct GivenUp {
    uintptr_t       addr;
    size_t          size;
    int             slot; // of a thread that ended, or 0
    struct GivenUp *next;
} GivenUp;

typedef struct RaceState {
    Slot    *slots;
    int      nslots;
    int      last_number;
    Clock    host;
    HashMap  pages; // page number -> Page
    Page    *last_page;
    HashMap  reported; // "kind|place|place"
    unsigned evict;
    // By threads without the GIL, for the next one to start with it.
    pthread_mutex_t given_up_lock;
    GivenUp        *given_up;
} RaceState;

static void *checked_realloc(void *p, size_t size) {
    p = realloc(p, size);
    if (!p)
        error("out of memory in the race checker");
    return p;
}

// ---- Clocks ----

static uint32_t clock_get(const Clock *c, int slot) {
    return slot < c->len ? c->at[slot] : 0;
}

static void clock_grow(Clock *c, int len) {
    if (len <= c->len)
        return;
    c->at = checked_realloc(c->at, (size_t)len * sizeof(*c->at));
    memset(c->at + c->len, 0, (size_t)(len - c->len) * sizeof(*c->at));
    c->len = len;
}

static void clock_join(Clock *to, const Clock *from) {
    clock_grow(to, from->len);
    for (int i = 0; i < from->len; i++)
        if (from->at[i] > to->at[i])
            to->at[i] = from->at[i];
}

static void clock_clear(Clock *c) {
    free(c->at);
    *c = (Clock){0};
}

static void clock_set(Clock *to, const Clock *from) {
    clock_clear(to);
    clock_join(to, from);
}

static Slot *running(VirtualMachine *vm) {
    return &vm->race->slots[cccc_thrd_race_slot(vm)];
}

// What the thread does next is not covered by the clock it just gave away.
static void tick(RaceState *r, const Slot *s) {
    s->clock.at[s - r->slots]++;
}

static void add_slot(RaceState *r) {
    r->slots = checked_realloc(r->slots,
                               (size_t)(r->nslots + 1) * sizeof(*r->slots));
    r->slots[r->nslots++] = (Slot){0};
}

// Hands `slot` to a thread that starts after `from`. The slot's own count goes
// on, so its old accesses stay older.
static void take_slot(RaceState *r, int slot, int number, const Clock *from) {
    Slot    *s   = &r->slots[slot];
    uint32_t own = clock_get(&s->clock, slot);
    clock_clear(&s->clock);
    clock_clear(&s->pending);
    clock_clear(&s->released);
    if (from)
        clock_join(&s->clock, from);
    clock_grow(&s->clock, slot + 1);
    *s = (Slot){.clock = s->clock, .number = number, .started = own + 1};
    s->clock.at[slot] = own + 1;
}

static int free_slot(const RaceState *r) {
    if (r->nslots >= SLOTS_BEFORE_REUSE)
        for (int i = 1; i < r->nslots; i++)
            if (r->slots[i].ended)
                return i;
    return r->nslots;
}

// ---- Shadow memory ----

static Page *find_page(RaceState *r, uintptr_t addr, bool create) {
    uintptr_t base = addr - addr % PAGE_BYTES;
    if (r->last_page && r->last_page->base == base)
        return r->last_page;
    long long key  = (long long)(base / PAGE_BYTES);
    Page     *page = hashmap_get_int(&r->pages, key);
    if (!page && create) {
        page = calloc(1, sizeof(*page));
        if (!page)
            error("out of memory in the race checker");
        page->base = base;
        hashmap_put_int(&r->pages, key, page);
    }
    if (page)
        r->last_page = page;
    return page;
}

static void forget_object(SyncObject **link) {
    SyncObject *o = *link;
    *link         = o->next;
    clock_clear(&o->clock);
    free(o);
}

static void free_page(Page *page) {
    while (page->objects)
        forget_object(&page->objects);
    free(page);
}

// Forgets the part of [start, end) in `page`, and the page if nothing is left.
static void forget_in_page(RaceState *r, Page *page, uintptr_t start,
                           uintptr_t end) {
    if (start <= page->base && end >= page->base + PAGE_BYTES) {
        if (r->last_page == page)
            r->last_page = NULL;
        hashmap_delete_int(&r->pages, (long long)(page->base / PAGE_BYTES));
        free_page(page);
        return;
    }
    uintptr_t from = start > page->base ? start - page->base : 0;
    uintptr_t to   = end - page->base;
    if (to > PAGE_BYTES)
        to = PAGE_BYTES;
    for (uintptr_t g = from / GRANULE; g * GRANULE < to; g++)
        memset(page->cells[g], 0, sizeof(page->cells[g]));
    for (SyncObject **o = &page->objects; *o;) {
        uintptr_t at = (uintptr_t)(*o)->addr;
        if (at >= start && at < end)
            forget_object(o);
        else
            o = &(*o)->next;
    }
}

typedef struct {
    RaceState *r;
    uintptr_t  start, end;
} ForgetRange;

static int forget_if_inside(char *key, int keylen, void *val, void *data) {
    (void)key, (void)keylen;
    ForgetRange *f    = data;
    Page        *page = val;
    if (page->base < f->end && page->base + PAGE_BYTES > f->start)
        forget_in_page(f->r, page, f->start, f->end);
    return 0;
}

static void forget_range(RaceState *r, uintptr_t start, size_t size) {
    uintptr_t end = start + size;
    if (!size)
        return;
    // A stack is reserved far larger than it is used.
    if (size / PAGE_BYTES > (size_t)r->pages.used) {
        ForgetRange f = {r, start, end};
        hashmap_foreach(&r->pages, forget_if_inside, &f);
        return;
    }
    for (uintptr_t at = start - start % PAGE_BYTES; at < end;
         at += PAGE_BYTES) {
        Page *page = find_page(r, at, false);
        if (page)
            forget_in_page(r, page, start, end);
    }
}

static void take_given_up(RaceState *r) {
    pthread_mutex_lock(&r->given_up_lock);
    GivenUp *g  = r->given_up;
    r->given_up = NULL;
    pthread_mutex_unlock(&r->given_up_lock);
    while (g) {
        GivenUp *next = g->next;
        forget_range(r, g->addr, g->size);
        if (g->slot)
            r->slots[g->slot].ended = true;
        free(g);
        g = next;
    }
}

static void give_up(RaceState *r, GivenUp what) {
    GivenUp *g = checked_realloc(NULL, sizeof(*g));
    *g         = what;
    pthread_mutex_lock(&r->given_up_lock);
    g->next     = r->given_up;
    r->given_up = g;
    pthread_mutex_unlock(&r->given_up_lock);
}

void cc_race_forget(VirtualMachine *vm, const void *addr, size_t size) {
    RaceState *r = vm->race;
    if (!r || !addr)
        return;
    if (cccc_gil_held(vm))
        forget_range(r, (uintptr_t)addr, size);
    else
        give_up(r, (GivenUp){.addr = (uintptr_t)addr, .size = size});
}

void cc_race_forget_host_block(VirtualMachine *vm, void *ptr) {
    if (vm->race && ptr)
        cc_race_forget(vm, ptr, host_block_size(ptr));
}

// ---- Reports ----

static void place(VirtualMachine *vm, uint32_t pc, char *buf, size_t size) {
    File *file = NULL;
    int   line = 0;
    if (cc_get_source_location(vm, pc, &file, &line, NULL) && file)
        snprintf(buf, size, "%s:%d", file->name, line);
    else
        snprintf(buf, size, "an unknown place");
}

static void print_access(VirtualMachine *vm, const Access *a,
                         const char *where) {
    const Slot *s    = &vm->race->slots[a->slot];
    const char *what = a->kind & RACE_WRITE ? "write" : "read";
    fprintf(stderr, "%s%s at %s by ",
            a->kind & RACE_ATOMIC ? "atomic " : "", what, where);
    if (a->time < s->started)
        fprintf(stderr, "a finished thread\n");
    else if (s->number)
        fprintf(stderr, "thread %d\n", s->number);
    else
        fprintf(stderr, "main\n");
}

static void report(VirtualMachine *vm, const Access *old, const Access *new,
                   const void *addr) {
    bool mixed = (old->kind ^ new->kind) & RACE_ATOMIC;
    char was[1024], is[1024], key[2100];
    place(vm, old->pc, was, sizeof was);
    place(vm, new->pc, is, sizeof is);
    // Either thread may get there first.
    bool swap = strcmp(was, is) > 0;
    snprintf(key, sizeof key, "%d|%s|%s", mixed, swap ? is : was,
             swap ? was : is);
    if (hashmap_get(&vm->race->reported, key))
        return;
    hashmap_put(&vm->race->reported, key, (void *)1);
    fprintf(stderr, "\n====== %s DETECTED ======\n",
            mixed ? "MIXED ATOMIC/NON-ATOMIC ACCESS" : "DATA RACE");
    print_access(vm, old, was);
    print_access(vm, new, is);
    fprintf(stderr,
            "Nothing orders these accesses (address %p)\n"
            "================================\n",
            addr);
}

// ---- Accesses ----

// Whether whatever races with `b` also races with `a`, given the same thread
// and time.
static bool stands_for(const Access *a, const Access *b) {
    return !(b->bytes & ~a->bytes) &&
           (a->kind & RACE_WRITE || !(b->kind & RACE_WRITE)) &&
           (!(a->kind & RACE_ATOMIC) || b->kind & RACE_ATOMIC);
}

static bool conflict(const Access *a, const Access *b) {
    return a->slot != b->slot && a->bytes & b->bytes &&
           (a->kind | b->kind) & RACE_WRITE &&
           !(a->kind & b->kind & RACE_ATOMIC);
}

static void record(RaceState *r, Access *cell, const Access *a,
                   const Clock *now) {
    int unused = -1, same = -1, ordered = -1;
    for (int i = 0; i < CELL_ACCESSES; i++) {
        Access *e      = &cell[i];
        bool    before = e->bytes && e->time <= clock_get(now, e->slot);
        // Anything racing with an earlier, weaker access races with this one.
        if (before && stands_for(a, e))
            e->bytes = 0;
        if (!e->bytes)
            unused = i;
        else if (e->slot == a->slot && e->time == a->time &&
                 e->kind == a->kind)
            same = i;
        else if (before)
            ordered = i;
    }
    if (unused >= 0) {
        cell[unused] = *a;
    } else if (same >= 0) {
        cell[same].bytes |= a->bytes;
        cell[same].pc     = a->pc;
    } else {
        cell[ordered >= 0 ? ordered : (int)(r->evict++ % CELL_ACCESSES)] = *a;
    }
}

static void access_range(VirtualMachine *vm, uintptr_t addr, size_t size,
                         int kind) {
    RaceState  *r    = vm->race;
    int         slot = cccc_thrd_race_slot(vm);
    const Clock now  = r->slots[slot].clock;
    Access      a    = {.pc   = vm->pc - 1, // inside the running instruction
                        .time = now.at[slot],
                        .slot = (uint16_t)slot,
                        .kind = (uint8_t)kind};
    for (uintptr_t end = addr + size; addr < end;) {
        unsigned  offset = addr % GRANULE;
        uintptr_t left   = end - addr;
        unsigned  n = left < GRANULE - offset ? (unsigned)left : GRANULE - offset;
        a.bytes      = (uint8_t)(((1u << n) - 1) << offset);
        Page   *page = find_page(r, addr, true);
        Access *cell = page->cells[(addr - page->base) / GRANULE];
        bool    seen = false;
        for (int i = 0; i < CELL_ACCESSES && !seen; i++)
            seen = cell[i].bytes && cell[i].slot == a.slot &&
                   cell[i].time == a.time && stands_for(&cell[i], &a);
        if (!seen) {
            for (int i = 0; i < CELL_ACCESSES; i++)
                if (cell[i].bytes && conflict(&cell[i], &a) &&
                    cell[i].time > clock_get(&now, cell[i].slot))
                    report(vm, &cell[i], &a, (void *)addr);
            record(r, cell, &a, &now);
        }
        addr += n;
    }
}

static bool is_covered(Slot *s, const void *addr) {
    for (int i = 0; i < COVERS; i++) {
        Covered *c  = &s->covered[i];
        size_t   at = (size_t)((const char *)addr - c->addr);
        if (c->left && at < c->size) {
            c->left--;
            s->covers--;
            return true;
        }
    }
    return false;
}

static void cover(Slot *s, const void *addr, size_t size, int accesses) {
    Covered *c  = &s->covered[s->next_covered++ % COVERS];
    s->covers  += accesses - c->left;
    *c          = (Covered){addr, size, accesses};
}

void cc_race_access(VirtualMachine *vm, const void *addr, size_t size,
                    int kind) {
    Slot *s = running(vm);
    if (s->covers && is_covered(s, addr))
        return;
    access_range(vm, (uintptr_t)addr, size, kind);
}

void cc_race_check_as(VirtualMachine *vm, const void *addr, long long imm,
                      int kind) {
    cover(running(vm), addr, 1, (int)(imm >> 48));
    access_range(vm, (uintptr_t)addr + (int16_t)(imm & 0xffff),
                 (size_t)(imm >> 16 & 0xffffffff), kind);
}

// ---- Library calls ----

static size_t bounded_strlen(const char *s, size_t max) {
    const char *end = memchr(s, 0, max);
    return end ? (size_t)(end - s) : max;
}

// The bytes strncmp compares, terminator included.
static size_t compared(const char *a, const char *b, size_t max) {
    size_t n = 0;
    while (n < max && a[n] && a[n] == b[n])
        n++;
    return n < max ? n + 1 : max;
}

enum {
    CALL_MEMCPY, CALL_MEMMOVE, CALL_MEMSET, CALL_MEMCMP,
    CALL_STRLEN, CALL_STRCPY, CALL_STRNCPY, CALL_STRCAT, CALL_STRNCAT,
    CALL_STRCMP, CALL_STRNCMP, CALL_STRCHR, CALL_STRRCHR,
    LIBRARY_CALLS,
};

static const struct {
    const char *name;
    int         nargs;
} library_calls[LIBRARY_CALLS] = {
    [CALL_MEMCPY] = {"memcpy", 3},   [CALL_MEMMOVE] = {"memmove", 3},
    [CALL_MEMSET] = {"memset", 3},   [CALL_MEMCMP] = {"memcmp", 3},
    [CALL_STRLEN] = {"strlen", 1},   [CALL_STRCPY] = {"strcpy", 2},
    [CALL_STRNCPY] = {"strncpy", 3}, [CALL_STRCAT] = {"strcat", 2},
    [CALL_STRNCAT] = {"strncat", 3}, [CALL_STRCMP] = {"strcmp", 2},
    [CALL_STRNCMP] = {"strncmp", 3}, [CALL_STRCHR] = {"strchr", 2},
    [CALL_STRRCHR] = {"strrchr", 2},
};

static void library_access(VirtualMachine *vm, const void *addr, size_t size,
                           int kind) {
    if (!size)
        return;
    if (vm->race_on)
        access_range(vm, (uintptr_t)addr, size, kind);
    if (vm->dbg.watch_accesses)
        cc_debug_watch_access(vm, addr, size,
                              kind == RACE_READ ? WATCH_READ : WATCH_WRITE);
}

void cc_trace_library_call(VirtualMachine *vm, const char *name,
                          const long long *args, int nargs) {
    int call = 0;
    while (call < LIBRARY_CALLS && strcmp(library_calls[call].name, name))
        call++;
    if (call == LIBRARY_CALLS || nargs != library_calls[call].nargs)
        return;
    char       *a = (char *)args[0];
    const char *b = nargs > 1 ? (const char *)args[1] : NULL;
    size_t      n = nargs > 2 ? (size_t)args[2] : 0;
    size_t      read_a = 0, read_b = 0, write_at = 0, written = 0;
    switch (call) {
        case CALL_MEMCPY:
        case CALL_MEMMOVE: read_b = written = n; break;
        case CALL_MEMSET: written = n; break;
        case CALL_MEMCMP: read_a = read_b = n; break;
        case CALL_STRLEN:
        case CALL_STRRCHR: read_a = strlen(a) + 1; break;
        case CALL_STRCPY: read_b = written = strlen(b) + 1; break;
        case CALL_STRNCPY:
            read_b  = compared(b, b, n);
            written = n;
            break;
        case CALL_STRCAT:
        case CALL_STRNCAT:
            write_at = strlen(a);
            read_a   = write_at + 1;
            read_b = call == CALL_STRCAT ? strlen(b) + 1 : compared(b, b, n);
            written = (call == CALL_STRCAT ? strlen(b) : bounded_strlen(b, n)) + 1;
            break;
        case CALL_STRCMP: read_a = read_b = compared(a, b, SIZE_MAX); break;
        case CALL_STRNCMP: read_a = read_b = compared(a, b, n); break;
        case CALL_STRCHR: {
            const char *found = strchr(a, (int)args[1]);
            read_a = found ? (size_t)(found - a) + 1 : strlen(a) + 1;
            break;
        }
    }
    library_access(vm, a, read_a, RACE_READ);
    library_access(vm, b, read_b, RACE_READ);
    library_access(vm, a + write_at, written, RACE_WRITE);
}

// ---- Ordering ----

static Clock *object_clock(RaceState *r, const void *object, bool create) {
    if (!object)
        return &r->host;
    Page *page = find_page(r, (uintptr_t)object, create);
    if (!page)
        return NULL;
    for (SyncObject *o = page->objects; o; o = o->next)
        if (o->addr == object)
            return &o->clock;
    if (!create)
        return NULL;
    SyncObject *o = checked_realloc(NULL, sizeof(*o));
    *o            = (SyncObject){.addr = object, .next = page->objects};
    page->objects = o;
    return &o->clock;
}

void cc_race_release(VirtualMachine *vm, const void *object) {
    if (!vm->race_on)
        return;
    Slot *s = running(vm);
    clock_join(object_clock(vm->race, object, true), &s->clock);
    tick(vm->race, s);
}

void cc_race_acquire(VirtualMachine *vm, const void *object) {
    if (!vm->race_on)
        return;
    const Clock *c = object_clock(vm->race, object, false);
    if (c)
        clock_join(&running(vm)->clock, c);
}

// memory_order values as <stdatomic.h> numbers them.
enum { RELAXED, CONSUME, ACQUIRE, RELEASE, ACQ_REL, SEQ_CST };

static int order_of(int order_bits) {
    return order_bits & 7 ? (order_bits & 7) - 1 : SEQ_CST;
}

void cc_race_atomic(VirtualMachine *vm, const void *addr, size_t size,
                    RaceAtomicOp op, int order_bits) {
    RaceState *r     = vm->race;
    Slot      *s     = running(vm);
    int        order = order_of(order_bits);
    if (op != RACE_STORE) {
        const Clock *c = object_clock(r, addr, false);
        if (c)
            clock_join(order == RELAXED || order == RELEASE ? &s->pending
                                                            : &s->clock,
                       c);
    }
    access_range(vm, (uintptr_t)addr, size,
                 RACE_ATOMIC | (op == RACE_LOAD ? RACE_READ : RACE_WRITE));
    if (op == RACE_LOAD)
        return;
    bool   releases = order >= RELEASE;
    Clock *c        = object_clock(r, addr, releases || s->released.len);
    if (!c)
        return;
    // A read-modify-write continues the release sequence it read from; a store
    // starts over.
    if (op == RACE_STORE)
        clock_clear(c);
    clock_join(c, releases ? &s->clock : &s->released);
    if (releases)
        tick(r, s);
}

void cc_race_atomic_as(VirtualMachine *vm, const void *addr, long long imm,
                       RaceAtomicOp op) {
    size_t size = (size_t)(imm & 0xffffffff);
    cc_race_atomic(vm, addr, size, op, (int)(imm >> 32 & 0xff));
    cover(running(vm), addr, size, (int)(imm >> 48));
}

void cc_race_fence(VirtualMachine *vm, int order_bits) {
    Slot *s     = running(vm);
    int   order = order_of(order_bits);
    if (order != RELAXED && order != RELEASE)
        clock_join(&s->clock, &s->pending);
    if (order >= RELEASE) {
        clock_set(&s->released, &s->clock);
        tick(vm->race, s);
    }
}

// ---- Threads ----

int cc_race_thread_new(VirtualMachine *vm, bool from_host) {
    if (!(vm->flags & CCCC_THREAD_SAFETY))
        return 0;
    RaceState *r = vm->race;
    if (!r) {
        r = vm->race = calloc(1, sizeof(*r));
        if (!r)
            error("out of memory in the race checker");
        pthread_mutex_init(&r->given_up_lock, NULL);
        add_slot(r);
        take_slot(r, 0, 0, NULL);
    }
    vm->race_on = true;
    cc_update_trace_memory(vm);
    take_given_up(r);
    int slot = free_slot(r);
    if (slot > MAX_SLOTS)
        error("too many threads for -fthread-safety");
    if (slot == r->nslots)
        add_slot(r);
    if (from_host) {
        take_slot(r, slot, ++r->last_number, &r->host);
        return slot;
    }
    Slot *creator = running(vm);
    take_slot(r, slot, ++r->last_number, &creator->clock);
    tick(r, creator);
    return slot;
}

void cc_race_thread_join(VirtualMachine *vm, int slot) {
    if (vm->race_on && slot)
        clock_join(&running(vm)->clock, &vm->race->slots[slot].clock);
}

void cc_race_thread_end(VirtualMachine *vm, int slot) {
    if (!vm->race || !slot)
        return;
    if (cccc_gil_held(vm))
        vm->race->slots[slot].ended = true;
    else
        give_up(vm->race, (GivenUp){.slot = slot});
}

void cc_race_settle(VirtualMachine *vm) {
    RaceState *r = vm->race;
    if (!r)
        return;
    for (int i = 1; i < r->nslots; i++) {
        clock_join(&r->slots[0].clock, &r->slots[i].clock);
        tick(r, &r->slots[i]);
    }
    hashmap_deinit(&r->reported);
    r->reported = (HashMap){0};
}

static int free_page_entry(char *key, int keylen, void *val, void *data) {
    (void)key, (void)keylen, (void)data;
    free_page(val);
    return 0;
}

static void forget_all(RaceState *r) {
    take_given_up(r);
    hashmap_foreach(&r->pages, free_page_entry, NULL);
    hashmap_deinit(&r->pages);
    hashmap_deinit(&r->reported);
    r->pages     = (HashMap){0};
    r->reported  = (HashMap){0};
    r->last_page = NULL;
}

void cc_race_recompiled(VirtualMachine *vm) {
    if (!vm->race)
        return;
    forget_all(vm->race);
    vm->race_on = vm->flags & CCCC_THREAD_SAFETY;
    cc_update_trace_memory(vm);
}

void cc_race_free(VirtualMachine *vm) {
    RaceState *r = vm->race;
    if (!r)
        return;
    vm->race    = NULL;
    vm->race_on = false;
    cc_update_trace_memory(vm);
    forget_all(r);
    for (int i = 0; i < r->nslots; i++) {
        clock_clear(&r->slots[i].clock);
        clock_clear(&r->slots[i].pending);
        clock_clear(&r->slots[i].released);
    }
    clock_clear(&r->host);
    pthread_mutex_destroy(&r->given_up_lock);
    free(r->slots);
    free(r);
}
