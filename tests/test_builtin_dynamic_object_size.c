// CCCC_LEAKS_KEEP_VM_HEAP
// CCCC_NATIVE_SKIP: __builtin_dynamic_object_size reads the VM allocation header (native.md divergences)
// CCCC_FLAGS: --testing
// Not run natively: __builtin_dynamic_object_size lowers to clang's own
// builtin natively, which lacks CCCC's VM-level AllocHeader tracking.
// Tests for __builtin_dynamic_object_size(ptr, type).
//
// type bits (same encoding as __builtin_object_size):
//   bit 0 = 0 → whole base object; bit 0 = 1 → nearest subobject
//   bit 1 = 0 → max fallback (size_t)-1; bit 1 = 1 → min fallback 0
//
// Static fold: when the backing object is statically known (stack/global
// array, constant-offset chain) the result is computed at compile time
// (identical to __builtin_object_size).
//
// Runtime path, heap: uses the VM heap (-V / --no-vm-heap) so that malloc/
// calloc/realloc are routed through the MALC/CALC/REALC opcodes which write
// an AllocHeader before each allocation and record the base address in
// vm->sorted_allocs.  DYNOBJSZ binary-searches sorted_allocs for the
// allocation containing the pointer (base or interior) and returns
// AllocHeader.requested_size - offset.  alloca()/VLA buffers also resolve
// through this path: both lower to ALCA (a VM heap bump allocation with the
// same AllocHeader/sorted_allocs shape as MALC), so they carry a full
// AllocHeader with no separate mechanism needed.
//
// Runtime path, stack: a stack object seen through an opaque pointer has no
// recorded extent, so it takes the conservative fallback.
//
// Conservative fallback: freed pointers, out-of-bounds interior pointers
// (past requested_size, e.g. into alignment padding), dangling pointers into
// a stack frame that has already returned, and any other pointer with no
// resolvable provenance all return (size_t)-1 (type 0/1) or 0 (type 2/3).

#include <stddef.h>
#include <stdlib.h>

// ---------------------------------------------------------------------------
// Static fold — same as __builtin_object_size for statically-known objects.
// No -V/--no-vm-heap needed: these are resolved at compile time.
// ---------------------------------------------------------------------------

[[cccc::test]]
void test_dynobj_static_array_type0(void) {
    char   buf[64];
    size_t sz = __builtin_dynamic_object_size(buf, 0);
    AssertEq((unsigned long long)sz, 64ULL);
}

[[cccc::test]]
void test_dynobj_static_array_type2(void) {
    char   buf[64];
    size_t sz = __builtin_dynamic_object_size(buf, 2);
    AssertEq((unsigned long long)sz, 64ULL);
}

[[cccc::test]]
void test_dynobj_static_array_offset(void) {
    char buf[64];
    // &buf[10] → 64 - 10 = 54 bytes remaining
    size_t sz = __builtin_dynamic_object_size(&buf[10], 0);
    AssertEq((unsigned long long)sz, 54ULL);
}

[[cccc::test]]
void test_dynobj_static_array_sub_inline(void) {
    // #701: constant ND_SUB is now peeled by objsize_resolve_ptr, same as
    // __builtin_object_size's static fold.
    char   buf[64];
    size_t sz = __builtin_dynamic_object_size(buf + 16 - 4, 0);
    AssertEq((unsigned long long)sz, 52ULL);
}

[[cccc::test]]
void test_dynobj_static_scalar(void) {
    int    x  = 0;
    size_t sz = __builtin_dynamic_object_size(&x, 0);
    AssertEq((unsigned long long)sz, (unsigned long long)sizeof(int));
}

[[cccc::test]]
void test_dynobj_static_struct_subobject(void) {
    struct {
        int  a;
        char b[8];
    } s;
    // type 1: subobject (the member b) = 8 bytes
    size_t sub = __builtin_dynamic_object_size(&s.b, 1);
    AssertEq((unsigned long long)sub, 8ULL);
    // type 0: whole object remaining from &s.b
    size_t whole = __builtin_dynamic_object_size(&s.b, 0);
    AssertEq((unsigned long long)whole,
             (unsigned long long)(sizeof(s) - sizeof(int)));
}

// ---------------------------------------------------------------------------
// Runtime heap sizing via DYNOBJSZ + AllocHeader.
// Requires the VM heap (i.e. no -V/--no-vm-heap) so malloc/calloc/realloc
// go through MALC/CALC/REALC
// and write the AllocHeader that DYNOBJSZ reads at runtime.
// ---------------------------------------------------------------------------

[[cccc::test(flags = "-V")]]
void test_dynobj_heap_malloc_type0(void) {
    char *p = malloc(64);
    AssertNotNull(p);
    size_t sz = __builtin_dynamic_object_size(p, 0);
    AssertEq((unsigned long long)sz, 64ULL);
    free(p);
}

[[cccc::test(flags = "-V")]]
void test_dynobj_heap_malloc_type1(void) {
    // type 1 (subobject): for a base pointer the subobject IS the whole
    // allocation — same result as type 0.
    char *p = malloc(128);
    AssertNotNull(p);
    size_t sz = __builtin_dynamic_object_size(p, 1);
    AssertEq((unsigned long long)sz, 128ULL);
    free(p);
}

[[cccc::test(flags = "-V")]]
void test_dynobj_heap_malloc_type2(void) {
    // type 2: fallback for unknowns is 0, but VM heap base pointers are
    // known at runtime → returns requested_size.
    char *p = malloc(32);
    AssertNotNull(p);
    size_t sz = __builtin_dynamic_object_size(p, 2);
    AssertEq((unsigned long long)sz, 32ULL);
    free(p);
}

[[cccc::test(flags = "-V")]]
void test_dynobj_heap_malloc_type3(void) {
    // type 3: subobject + min fallback.
    char *p = malloc(16);
    AssertNotNull(p);
    size_t sz = __builtin_dynamic_object_size(p, 3);
    AssertEq((unsigned long long)sz, 16ULL);
    free(p);
}

[[cccc::test(flags = "-V")]]
void test_dynobj_heap_calloc(void) {
    int *p = calloc(10, sizeof(int));
    AssertNotNull(p);
    size_t sz = __builtin_dynamic_object_size(p, 0);
    AssertEq((unsigned long long)sz, (unsigned long long)(10 * sizeof(int)));
    free(p);
}

[[cccc::test(flags = "-V")]]
void test_dynobj_heap_realloc(void) {
    char *p = malloc(32);
    AssertNotNull(p);
    p = realloc(p, 128);
    AssertNotNull(p);
    size_t sz = __builtin_dynamic_object_size(p, 0);
    AssertEq((unsigned long long)sz, 128ULL);
    free(p);
}

// #699: reallocarray routes through REALCA -> REALC -> MALC on the VM-heap
// path, so the resulting allocation gets a real AllocHeader and is recorded
// in sorted_allocs exactly like realloc's -- this is the proof that REALCA
// delivers the heap-safety parity it was added for, not just a working
// return value.
[[cccc::test]]
void test_dynobj_heap_reallocarray(void) {
    int *base = malloc(4 * sizeof(int));
    AssertNotNull(base);
    int *p = reallocarray(base, 8, sizeof(int));
    AssertNotNull(p);
    size_t sz = __builtin_dynamic_object_size(p, 0);
    AssertEq((unsigned long long)sz, (unsigned long long)(8 * sizeof(int)));
    free(p);
}

// ---------------------------------------------------------------------------
// Stack objects seen through an opaque pointer: the VM records no stack
// extents, so the answer is the conservative fallback (type 0/1: (size_t)-1,
// type 2/3: 0).
// ---------------------------------------------------------------------------

// Helper: function-parameter pointer has no statically-known backing object,
// so this exercises the runtime path rather than the compile-time fold.
static size_t param_obj_size(void *dst) {
    return __builtin_dynamic_object_size(dst, 0);
}

[[cccc::test]]
void test_dynobj_param_ptr_type0(void) {
    char buf[8];
    size_t sz = param_obj_size(buf);
    AssertEq((unsigned long long)sz, (unsigned long long)(size_t)-1);
}

static size_t param_obj_size_type2(void *dst) {
    return __builtin_dynamic_object_size(dst, 2);
}

[[cccc::test]]
void test_dynobj_param_ptr_type2(void) {
    char buf[8];
    size_t sz = param_obj_size_type2(buf);
    AssertEq((unsigned long long)sz, 0ULL);
}

// ---------------------------------------------------------------------------
// Interior heap pointers (p + k) — resolved via the vm->sorted_allocs
// base-address range query (binary search for the containing allocation).
// ---------------------------------------------------------------------------

[[cccc::test(flags = "-V")]]
void test_dynobj_interior_heap_ptr_type0(void) {
    char *p = malloc(64);
    AssertNotNull(p);
    char *interior = p + 10;
    // 64 - 10 = 54 bytes remaining.
    size_t sz = __builtin_dynamic_object_size(interior, 0);
    AssertEq((unsigned long long)sz, 54ULL);
    free(p);
}

[[cccc::test(flags = "-V")]]
void test_dynobj_interior_heap_ptr_type2(void) {
    char *p = malloc(64);
    AssertNotNull(p);
    char  *interior = p + 40;
    size_t sz       = __builtin_dynamic_object_size(interior, 2);
    AssertEq((unsigned long long)sz, 24ULL);
    free(p);
}

[[cccc::test(flags = "-V")]]
void test_dynobj_interior_heap_ptr_last_byte(void) {
    // Pointer to the very last valid byte: 1 byte remaining.
    char *p = malloc(32);
    AssertNotNull(p);
    char  *interior = p + 31;
    size_t sz       = __builtin_dynamic_object_size(interior, 0);
    AssertEq((unsigned long long)sz, 1ULL);
    free(p);
}

[[cccc::test(flags = "-V")]]
void test_dynobj_interior_heap_ptr_out_of_bounds_conservative(void) {
    // Pointer past the end of the requested allocation (e.g. into 8-byte
    // alignment padding) is out of bounds → conservative fallback, never a
    // false (too-large) claim.
    char *p = malloc(3);
    AssertNotNull(p);
    char  *past_end = p + 8; // rounded allocation is 8 bytes, requested is 3
    size_t sz       = __builtin_dynamic_object_size(past_end, 0);
    AssertEq((unsigned long long)sz, (unsigned long long)(size_t)-1);
    free(p);
}

[[cccc::test(flags = "-V")]]
void test_dynobj_interior_heap_ptr_freed_conservative(void) {
    // Interior pointer into a freed allocation → conservative fallback.
    char *p = malloc(64);
    AssertNotNull(p);
    char *interior = p + 10;
    free(p);
    size_t sz = __builtin_dynamic_object_size(interior, 0);
    AssertEq((unsigned long long)sz, (unsigned long long)(size_t)-1);
}

[[cccc::test(flags = "-V")]]
void test_dynobj_multiple_allocs_interior_lookup(void) {
    // Ensures the binary search picks the correct allocation among several.
    char *a = malloc(16);
    char *b = malloc(32);
    char *c = malloc(64);
    AssertNotNull(a);
    AssertNotNull(b);
    AssertNotNull(c);

    size_t sz_a = __builtin_dynamic_object_size(a + 4, 0);
    size_t sz_b = __builtin_dynamic_object_size(b + 4, 0);
    size_t sz_c = __builtin_dynamic_object_size(c + 4, 0);
    AssertEq((unsigned long long)sz_a, 12ULL);
    AssertEq((unsigned long long)sz_b, 28ULL);
    AssertEq((unsigned long long)sz_c, 60ULL);

    free(a);
    free(b);
    free(c);
}

// ---------------------------------------------------------------------------
// FORTIFY_SOURCE-style wrapper using the dynamic size.
//
// Primary use-case: a bounds-checking memcpy wrapper that uses
// __builtin_dynamic_object_size to validate at runtime when dst is a VM
// heap pointer whose size is not statically known.
// ---------------------------------------------------------------------------

static void dynamic_safe_memcpy(void *dst, const void *src, size_t len) {
    size_t avail = __builtin_dynamic_object_size(dst, 0);
    if (avail != (size_t)-1 && len > avail) {
        // Would call __chk_fail in a real FORTIFY implementation.
        return;
    }
    char       *d = (char *)dst;
    const char *s = (const char *)src;
    for (size_t i = 0; i < len; i++)
        d[i] = s[i];
}

[[cccc::test(flags = "-V")]]
void test_dynobj_fortify_style_heap(void) {
    char *dst = malloc(16);
    AssertNotNull(dst);
    const char src[] = "hello";
    dynamic_safe_memcpy(dst, src, 5);
    // __builtin_dynamic_object_size(dst, 0) returns 16 → copy proceeds.
    AssertEq(dst[0], 'h');
    AssertEq(dst[4], 'o');
    free(dst);
}

// ---------------------------------------------------------------------------
// alloca()/VLA buffers (#648 follow-up to #640). Both lower to ALCA (a VM
// heap bump allocation with a full AllocHeader, #979), so they resolve
// through the same sorted_allocs path as malloc -- no new mechanism, just a
// regression lock proving it. No -V/--no-vm-heap needed: ALCA always carries
// an AllocHeader.
// ---------------------------------------------------------------------------

[[cccc::test]]
void test_dynobj_alloca_base_and_interior(void) {
    char *p = __builtin_alloca(20);
    AssertEq((unsigned long long)__builtin_dynamic_object_size(p, 0), 20ULL);
    AssertEq((unsigned long long)__builtin_dynamic_object_size(p + 5, 0),
             15ULL);
}

[[cccc::test]]
void test_dynobj_alloca_type2(void) {
    char *p = __builtin_alloca(20);
    // type 2 (min fallback 0) still resolves to the real size when the
    // pointer is found -- the fallback direction only matters on a miss.
    AssertEq((unsigned long long)__builtin_dynamic_object_size(p, 2), 20ULL);
}

static size_t vla_dynobjsize(int n) {
    char buf[n]; // VLA -- lowered to alloca(vla_size)
    return __builtin_dynamic_object_size(buf, 0);
}

static size_t vla_dynobjsize_interior(int n, int k) {
    char buf[n];
    return __builtin_dynamic_object_size(buf + k, 0);
}

[[cccc::test]]
void test_dynobj_vla_base_and_interior(void) {
    AssertEq((unsigned long long)vla_dynobjsize(10), 10ULL);
    AssertEq((unsigned long long)vla_dynobjsize_interior(10, 3), 7ULL);
}


typedef struct {
    int a[4];
} DynobjStruct16;

static size_t struct_obj_size(void *dst) {
    return __builtin_dynamic_object_size(dst, 0);
}

[[cccc::test]]
void test_dynobj_stack_struct_via_param(void) {
    DynobjStruct16 s;
    size_t         sz = struct_obj_size(&s);
    AssertEq((unsigned long long)sz, (unsigned long long)(size_t)-1);
}

// A pointer into a frame that has already returned takes the fallback too.
static char *dangling_stack_ptr(void) {
    char buf[24];
    return buf; // returning address of a local -- the pointer outlives it
}

[[cccc::test]]
void test_dynobj_stack_dangling_conservative(void) {
    char  *p  = dangling_stack_ptr();
    size_t sz = __builtin_dynamic_object_size(p, 0);
    AssertEq((unsigned long long)sz, (unsigned long long)(size_t)-1);
}

// ---------------------------------------------------------------------------
// Subobject queries (type 1/3) into a member whose object is only known at
// runtime: the answer is the smaller of what is left of the object and what
// is left of the member the expression names.
// ---------------------------------------------------------------------------

typedef struct {
    char x[6];
    int  y;
} DynobjInner;

typedef struct {
    int         a;
    char        buf[8];
    DynobjInner in;
    char        tail[4];
} DynobjOuter;

typedef union {
    char c[3];
    long l;
} DynobjUnion;

static size_t member_type1(DynobjOuter *p) {
    return __builtin_dynamic_object_size(p->buf, 1);
}
static size_t member_type3(DynobjOuter *p) {
    return __builtin_dynamic_object_size(p->buf, 3);
}
static size_t member_type0(DynobjOuter *p) {
    return __builtin_dynamic_object_size(p->buf, 0);
}
static size_t member_plus3(DynobjOuter *p) {
    return __builtin_dynamic_object_size(p->buf + 3, 1);
}
static size_t member_index(DynobjOuter *p, int i) {
    return __builtin_dynamic_object_size(&p->buf[i], 1);
}
static size_t member_nested(DynobjOuter *p) {
    return __builtin_dynamic_object_size(p->in.x, 1);
}
static size_t member_struct(DynobjOuter *p) {
    return __builtin_dynamic_object_size(&p->in, 1);
}
static size_t member_trailing(DynobjOuter *p) {
    return __builtin_dynamic_object_size(p->tail, 1);
}
static size_t member_union(DynobjUnion *u) {
    return __builtin_dynamic_object_size(u->c, 1);
}

[[cccc::test]]
void test_dynobj_subobject_heap(void) {
    DynobjOuter *p = malloc(sizeof *p);
    AssertEq((unsigned long long)member_type1(p), 8ULL);
    AssertEq((unsigned long long)member_type3(p), 8ULL);
    AssertEq((unsigned long long)member_type0(p),
             (unsigned long long)(sizeof *p - offsetof(DynobjOuter, buf)));
    AssertEq((unsigned long long)member_plus3(p), 5ULL);
    AssertEq((unsigned long long)member_index(p, 2), 6ULL);
    AssertEq((unsigned long long)member_index(p, 10), 0ULL);
    AssertEq((unsigned long long)member_nested(p), 6ULL);
    AssertEq((unsigned long long)member_struct(p),
             (unsigned long long)sizeof(DynobjInner));
    // The last array member may be used as a flexible array, so only the
    // allocation bounds it.
    AssertEq((unsigned long long)member_trailing(p), 4ULL);
    free(p);
}

[[cccc::test]]
void test_dynobj_subobject_truncated_allocation(void) {
    DynobjOuter *p = malloc(offsetof(DynobjOuter, buf) + 2);
    AssertEq((unsigned long long)member_type1(p), 2ULL);
    AssertEq((unsigned long long)__builtin_dynamic_object_size(p->buf + 1, 1),
             1ULL);
    free(p);
}

[[cccc::test]]
void test_dynobj_subobject_stack(void) {
    DynobjOuter s;
    AssertEq((unsigned long long)member_type1(&s), 8ULL);
    AssertEq((unsigned long long)member_index(&s, 7), 1ULL);
    DynobjUnion u;
    AssertEq((unsigned long long)member_union(&u), 3ULL);
}

[[cccc::test]]
void test_dynobj_subobject_unknown_object(void) {
    DynobjOuter *p = (DynobjOuter *)(size_t)0x1000;
    AssertEq((unsigned long long)member_type1(p), 8ULL);
    AssertEq((unsigned long long)member_type3(p), 8ULL);
}

[[cccc::test]]
void test_dynobj_subobject_index_evaluated_once(void) {
    DynobjOuter *p = malloc(sizeof *p);
    int          i = 1;
    AssertEq((unsigned long long)__builtin_dynamic_object_size(&p->buf[i++], 1),
             7ULL);
    AssertEq(i, 2);
    free(p);
}
