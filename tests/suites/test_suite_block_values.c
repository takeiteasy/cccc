// CCCC_FLAGS: --testing
// The inferred return type of a block, and the values it captures.
#include <cccc/testing.h>
#include <stdatomic.h>

#pragma cccc suite begin "block_values"

typedef struct { int x; } Plain;
typedef struct { const int c; int d; } Fixed;
typedef const int ConstInt;
typedef _Atomic int AtomicInt;
enum Color { RED = 3, BLUE };
typedef struct { _Alignas(32) int x; } Wide;

[[cccc::test]]
void test_atomic_values(void) {
    _Atomic int n = 42;
    atomic_int t = 2;
    AtomicInt u = 1;
    const _Atomic long a = 7;
    _Atomic double d = 1.5;
    _Atomic enum Color e = BLUE;
    int target = 9;
    int *_Atomic q = &target;
    _Atomic(Plain) s;
    Plain init = {40};
    s = init;

    int (^b)(void) = ^{ return n; };
    AssertEq(b(), 42);
    AssertEq(^{ return t; }(), 2);
    long (^l)(void) = ^{ return a; };
    AssertEq(l(), 7);
    double (^f)(void) = ^{ return d; };
    AssertEq(f() == 1.5, 1);
    enum Color (^c)(void) = ^{ return e; };
    AssertEq(c(), BLUE);
    int *(^p)(void) = ^{ return q; };
    AssertEq(*p(), 9);
    Plain (^g)(void) = ^{ return s; };
    AssertEq(g().x, 40);

    int (^first)(int) = ^(int k) { if (k) return u; return target; };
    int (^second)(int) = ^(int k) { if (k) return target; return u; };
    AssertEq(first(1) + first(0), 10);
    AssertEq(second(1) + second(0), 10);
    _Static_assert(_Generic(^{ return n; }, int (^)(void): 1, default: 0));
}

[[cccc::test]]
void test_const_captures(void) {
    const int k = 1;
    ConstInt named = 2;
    const volatile int v = 3;
    int target = 4;
    int *const p = &target;
    const int arr[2] = {5, 6};
    const Plain cs = {7};
    const Fixed fixed = {8, 9};
    Fixed member = {10, 11};
    __block const int boxed = 12;

    int (^b)(void) = ^{ return k + named + v + *p; };
    AssertEq(b(), 10);
    AssertEq(^{ return arr[0] * 10 + arr[1]; }(), 56);
    Plain (^s)(void) = ^{ return cs; };
    AssertEq(s().x, 7);
    AssertEq(^{ return fixed.c * 10 + fixed.d; }(), 89);
    AssertEq(^{ return member.c * 10 + member.d; }(), 111);
    AssertEq(^{ return boxed; }(), 12);
    // Through a second block and a nested function.
    int (^outer)(void) = ^{
        int (^inner)(void) = ^{ return k + fixed.d + arr[1]; };
        return inner();
    };
    AssertEq(outer(), 16);
    int nested(void) { return ^{ return k + fixed.c; }(); }
    AssertEq(nested(), 9);
    int reads(void) { return boxed + ^{ return boxed; }(); }
    AssertEq(reads(), 24);
}

static int captures(float fp, double dp, _Float16 hp) {
    float f = 2.5f;
    double d = -1.5;
    _Float16 h = 0.5f16;
    long double l = 3.25L;
    _Complex float c = 4.0f;
    const double cd = 6.5;
    int i = -7;
    double (^sum)(void) = ^double{ return f + d * 2 + h + l + (double)c + cd + i; };
    double (^params)(void) = ^double{ return fp + dp + hp; };
    float (^bare)(void) = ^{ return f; };
    double nested(void) { return ^{ return d + fp; }(); }
    double (^outer)(void) = ^{ return ^{ return d; }() + ^{ return f; }(); };
    d = 100;
    f = 100;
    AssertEq(sum() == 6.75, 1);
    AssertEq(params() == 7, 1);
    AssertEq(bare() == 2.5f, 1);
    AssertEq(nested() == 101, 1);
    AssertEq(outer() == 1, 1);
    return i;
}

[[cccc::test]]
void test_floating_captures(void) {
    AssertEq(captures(1, 2, 4), -7);
    double q = __builtin_nan("");
    AssertEq(^{ return q != q; }(), 1);
}

static int aligned(int n) {
    char pad[8] = {n};
    int k = 2;
    __int128 big = 20;
    Wide wide = {20};
    int (^b)(void) = ^{
        if ((unsigned long)&big % 16 || (unsigned long)&wide % 32)
            return -1;
        return (int)big + wide.x + k;
    };
    AssertEq(b(), 42);
    int (^outer)(void) = ^{ return ^{ return (unsigned long)&wide % 32 ? -1 : wide.x; }(); };
    AssertEq(outer(), 20);
    int nested(void) { return ^{ return (unsigned long)&big % 16 ? -1 : (int)big; }(); }
    AssertEq(nested(), 20);
    return n ? aligned(n - 1) : pad[0];
}

[[cccc::test]]
void test_aligned_captures(void) { AssertEq(aligned(4), 0); }

#pragma cccc suite end
