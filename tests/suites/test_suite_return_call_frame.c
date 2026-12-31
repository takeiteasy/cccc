// CCCC_FLAGS: --testing
// `return f(...)` reuses the caller's frame, so it has to stay an ordinary call
// when `f` may be given a pointer into that frame.

#include <cccc/testing.h>
#include <stdatomic.h>
#include <stdint.h>

typedef struct V {
    int a, b;
} V;

static const int          *g_ptr;
static _Atomic(const int *) g_atomic;
static uintptr_t           g_bits;

// Locals of their own, to overwrite a frame that was given up.
static int de(const int *p) {
    volatile int fill[8] = {9, 9, 9, 9, 9, 9, 9, 9};
    return *p + fill[3] - 9;
}

static int sum(const V *v) {
    volatile int fill[8] = {9, 9, 9, 9, 9, 9, 9, 9};
    return v->a + v->b + fill[3] - 9;
}

static int from_ptr(void) {
    volatile int fill[8] = {9, 9, 9, 9, 9, 9, 9, 9};
    return *g_ptr + fill[3] - 9;
}

static int from_atomic(void) {
    volatile int fill[8] = {9, 9, 9, 9, 9, 9, 9, 9};
    return *atomic_load(&g_atomic) + fill[3] - 9;
}

static int from_bits(void) {
    volatile int fill[8] = {9, 9, 9, 9, 9, 9, 9, 9};
    return *(const int *)g_bits + fill[3] - 9;
}

static int with_literal(void) {
    return sum(&(V){40, 2});
}

static int with_literal_member(void) {
    return de(&(V){1, 42}.b);
}

static int with_literal_element(void) {
    return de(&(int[]){1, 42}[1]);
}

static int with_literal_offset(void) {
    return de((int[]){1, 42} + 1);
}

static int with_literal_scalar(void) {
    return de(&(int){42});
}

static int with_literal_branch(void) {
    return de(g_ptr ? &(int){42} : &(int){42});
}

static int with_literal_variable(void) {
    int *q = &(int){42};
    return de(q);
}

static int with_literal_global(void) {
    g_ptr = &(int){42};
    return from_ptr();
}

static int with_statement(void) {
    int z = 42;
    return de(({ &z; }));
}

static int with_statement_variable(void) {
    int  z = 42;
    int *q = ({ &z; });
    return de(q);
}

static int with_integer(void) {
    int  z = 42;
    long q = (long)&z;
    return de((int *)q);
}

static int with_integer_global(void) {
    int z  = 42;
    g_bits = (uintptr_t)&z;
    return from_bits();
}

static int with_integer_aligned(void) {
    char buf[64];
    int *q = (int *)(((uintptr_t)buf + 15) & ~(uintptr_t)15);
    *q     = 42;
    return de(q);
}

static int with_integer_inverted(void) {
    int       z = 42;
    uintptr_t q = ~(uintptr_t)&z;
    return de((int *)~q);
}

static int with_atomic_store(void) {
    int z = 42;
    atomic_store(&g_atomic, &z);
    return from_atomic();
}

static int with_atomic_exchange(void) {
    int z = 42;
    atomic_exchange(&g_atomic, &z);
    return from_atomic();
}

static int with_array(void) {
    int  a[2] = {1, 42};
    int *q    = a + 1;
    return de(q);
}

static int with_row(void) {
    int a[2][2] = {{1, 2}, {42, 3}};
    return de(a[1]);
}

static int with_walked(void) {
    int  a[3] = {1, 2, 42};
    int *q    = a;
    q++;
    q += 1;
    return de(q);
}

#pragma cccc suite begin "return_call_frame"

[[cccc::test]]
void test_compound_literals(void) {
    AssertEq(with_literal(), 42);
    AssertEq(with_literal_member(), 42);
    AssertEq(with_literal_element(), 42);
    AssertEq(with_literal_offset(), 42);
    AssertEq(with_literal_scalar(), 42);
    AssertEq(with_literal_branch(), 42);
    AssertEq(with_literal_variable(), 42);
    AssertEq(with_literal_global(), 42);
}

[[cccc::test]]
void test_statement_expressions(void) {
    AssertEq(with_statement(), 42);
    AssertEq(with_statement_variable(), 42);
}

[[cccc::test]]
void test_integers(void) {
    AssertEq(with_integer(), 42);
    AssertEq(with_integer_global(), 42);
    AssertEq(with_integer_aligned(), 42);
    AssertEq(with_integer_inverted(), 42);
}

[[cccc::test]]
void test_atomics(void) {
    AssertEq(with_atomic_store(), 42);
    AssertEq(with_atomic_exchange(), 42);
}

[[cccc::test]]
void test_arrays(void) {
    AssertEq(with_array(), 42);
    AssertEq(with_row(), 42);
    AssertEq(with_walked(), 42);
}

static int count(const char *s, int n) {
    return *s ? count(s + 1, n + 1) : n;
}

// A pointer that is only passed on leaves the frame free for reuse. The flag
// keeps this out of native builds, where the calls need two million frames.
[[cccc::test(flags = "-1")]]
void test_deep_recursion(void) {
    static char text[2000001];
    for (int i = 0; i < 2000000; i++)
        text[i] = 'x';
    AssertEq(count(text, 0), 2000000);
}

#pragma cccc suite end
