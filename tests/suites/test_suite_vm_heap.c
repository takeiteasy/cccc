// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: exercises the VM's own heap
// malloc/free reuse freed blocks, split and coalesce, and keep alloca/VLA
// storage bounded.

#include <cccc/testing.h>
#pragma cccc suite begin "vm_heap"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <threads.h>

[[cccc::test]]
void test_free_reuses_blocks(void) {
    for (long i = 0; i < 1000000; i++) {
        char *p = malloc(64);
        Assert(p != nullptr);
        free(p);
    }
}

[[cccc::test]]
void test_free_reuses_blocks_with_snprintf(void) {
    for (long i = 0; i < 1000000; i++) {
        char *p = malloc(64);
        Assert(p != nullptr);
        snprintf(p, 64, "%ld", i);
        free(p);
    }
}

[[cccc::test]]
void test_freed_neighbours_coalesce(void) {
    enum { N = 40000 };
    static char *blocks[N];
    for (int i = 0; i < N; i++) {
        blocks[i] = malloc(1000);
        Assert(blocks[i] != nullptr);
    }
    for (int i = 0; i < N; i++)
        free(blocks[i]);
    // 40 MB of 1000-byte holes only fit these if they merged.
    char *big[5];
    for (int i = 0; i < 5; i++) {
        big[i] = malloc(8 << 20);
        Assert(big[i] != nullptr);
    }
    for (int i = 0; i < 5; i++)
        free(big[i]);
}

[[cccc::test]]
void test_realloc_growth_keeps_contents(void) {
    char *p = malloc(1);
    Assert(p != nullptr);
    p[0] = 7;
    for (size_t n = 2; n < (1 << 20); n += 4099) {
        p = realloc(p, n);
        Assert(p != nullptr);
        AssertEq(p[0], 7);
        p[n - 1] = 9;
    }
    free(p);
}

[[cccc::test]]
void test_realloc_shrink_and_regrow(void) {
    char *p = malloc(100);
    memset(p, 3, 100);
    char *q = realloc(p, 40);
    AssertEq(q[39], 3);
    q = realloc(q, 100);
    AssertEq(q[0], 3);
    free(q);
}

[[cccc::test]]
void test_aligned_alloc_after_churn(void) {
    for (int i = 0; i < 1000; i++)
        free(malloc((size_t)(i % 97) + 1));
    for (size_t align = 16; align <= 4096; align *= 2) {
        void *p = aligned_alloc(align, align);
        Assert(p != nullptr);
        AssertEq((unsigned long)p % align, 0ul);
        free(p);
    }
}

[[cccc::test]]
void test_calloc_zeroes_a_reused_block(void) {
    char *p = malloc(64);
    memset(p, 0xAB, 64);
    free(p);
    char *q = calloc(1, 64);
    for (int i = 0; i < 64; i++)
        AssertEq(q[i], 0);
    free(q);
}

[[cccc::test]]
void test_object_size_of_a_reused_block(void) {
    char *p = malloc(256);
    free(p);
    char *q = malloc(64);
    AssertEq(__builtin_dynamic_object_size(q, 0), (size_t)64);
    AssertEq(__builtin_dynamic_object_size(q + 10, 0), (size_t)54);
    AssertEq(__builtin_dynamic_object_size(q + 64, 0), (size_t)0);
    free(q);
}

static size_t vla_size(int n) {
    for (int i = 0; i < 400; i++) {
        char buf[n];
        buf[0] = 1;
        if (__builtin_dynamic_object_size(buf, 0) != (size_t)n)
            return 0;
    }
    return (size_t)n;
}

[[cccc::test]]
void test_vla_loop_stays_bounded_with_object_size(void) {
    // 400 x 1 MB would be 400 MB if a VLA's block were never freed.
    AssertEq(vla_size(1 << 20), (size_t)(1 << 20));
}

static int worker(void *arg) {
    for (int i = 0; i < 100000; i++) {
        char *p = malloc(48);
        if (!p)
            return 1;
        p[0] = (char)(long)arg;
        free(p);
    }
    return 0;
}

[[cccc::test]]
void test_threads_share_the_heap(void) {
    thrd_t a, b;
    thrd_create(&a, worker, (void *)1);
    thrd_create(&b, worker, (void *)2);
    int ra, rb;
    thrd_join(a, &ra);
    thrd_join(b, &rb);
    AssertEq(ra, 0);
    AssertEq(rb, 0);
}

#pragma cccc suite end
