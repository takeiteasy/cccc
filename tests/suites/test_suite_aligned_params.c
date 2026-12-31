// CCCC_FLAGS: --testing

// Suite: aligned(N) on a parameter.

#include <cccc/testing.h>
#include <stdarg.h>
#pragma cccc suite begin "aligned_params"

#define ALIGNED(n) __attribute__((aligned(n)))
#define OFF(x, n) ((unsigned long)&(x) % (n))

static int after(int a, int x ALIGNED(32), int b) {
    return OFF(x, 32) ? -1 : a * 100 + x * 10 + b;
}
static int before(ALIGNED(64) int x) { return OFF(x, 64) ? -1 : x; }
static double real(double x ALIGNED(32), float y ALIGNED(32)) {
    return OFF(x, 32) || OFF(y, 32) ? -1 : x + y;
}
static int pointer(const int *p ALIGNED(32)) { return OFF(p, 32) ? -1 : *p; }
static int array(int a[3] ALIGNED(32)) { return OFF(a, 32) ? -1 : a[2]; }

struct pair {
    int a, b;
};
static int whole(struct pair p ALIGNED(32)) {
    p.a++;
    return OFF(p, 32) ? -1 : p.a + p.b;
}
static int tenth(int a, int b, int c, int d, int e, int f, int g, int h, int i,
                 int x ALIGNED(32)) {
    return OFF(x, 32) ? -1 : a + b + c + d + e + f + g + h + i + x;
}
static int written(int x ALIGNED(32)) {
    int *p = &x;
    *p += 1;
    x *= 2;
    return x + *p;
}
static int recursive(int n ALIGNED(32)) {
    return OFF(n, 32) ? -1000 : n ? n + recursive(n - 1) : 0;
}
static int captured(int x ALIGNED(32)) {
    int inner(int a) { return a + x; }
    return inner(1) + ^{ return x; }();
}
static int variadic(int n ALIGNED(32), ...) {
    va_list ap;
    va_start(ap, n);
    int sum = OFF(n, 32) ? -1000 : 0;
    for (int i = 0; i < n; i++)
        sum += va_arg(ap, int);
    va_end(ap);
    return sum;
}
static int nothing(int x __attribute__((aligned))) { return OFF(x, 16); }
static int unpromoted(a, c) int a; char c ALIGNED(64); {
    return OFF(c, 64) ? -1 : a + c;
}
static int counted(int n, int (*a)[n++] ALIGNED(32)) {
    return OFF(a, 32) ? -1 : (*a)[1];
}
static int unused(int x ALIGNED(32)) { return 7; }
static int lowered(int x ALIGNED(1)) { return x; }

[[cccc::test]] void test_scalars(void) {
    AssertEq(after(1, 2, 3), 123);
    AssertEq(before(5), 5);
    AssertTrue(real(1.5, 2.25f) == 3.75);
    AssertEq(lowered(5), 5);
    AssertEq(unused(1), 7);
    AssertEq(nothing(1), 0);
    AssertEq(unpromoted(3, 5), 8);
}
[[cccc::test]] void test_pointers(void) {
    int v[] = {4, 5, 6};
    AssertEq(pointer(v), 4);
    AssertEq(array(v), 6);
    AssertEq(counted(3, &v), 5);
}
[[cccc::test]] void test_struct(void) {
    struct pair p = {1, 2};
    AssertEq(whole(p), 4);
    AssertEq(p.a, 1);
}
[[cccc::test]] void test_on_the_stack(void) {
    AssertEq(tenth(1, 2, 3, 4, 5, 6, 7, 8, 9, 10), 55);
}
[[cccc::test]] void test_written(void) { AssertEq(written(4), 20); }
[[cccc::test]] void test_recursive(void) { AssertEq(recursive(5), 15); }
[[cccc::test]] void test_captured(void) { AssertEq(captured(3), 7); }
[[cccc::test]] void test_variadic(void) { AssertEq(variadic(3, 1, 2, 3), 6); }
[[cccc::test]] void test_block(void) {
    int (^b)(int) = ^(int x ALIGNED(32)) { return OFF(x, 32) ? -1 : x; };
    AssertEq(b(9), 9);
}

#pragma cccc suite end
