// CCCC_FLAGS: --testing
#include <cccc/testing.h>
#include <stddef.h>

// Suite: aligned(N) on a typedef sets the alignment, lowering it as well as
// raising it. On a member it only raises; a variable's is in
// test_suite_attr_aligned_var.c.

typedef double d4 __attribute__((aligned(32)));
typedef d4 d4l __attribute__((aligned(8)));
typedef long long ll __attribute__((aligned(4)));
typedef __attribute__((aligned(4))) long long ll_decl;
typedef long long ll_c23 [[gnu::aligned(4)]];
typedef long long e4 __attribute__((aligned(4))), e8;
typedef ll ll2 __attribute__((aligned(2)));
typedef ll ll_arr[3];
typedef long long big __attribute__((aligned(16))) __attribute__((aligned(4)));
typedef struct { double d; } sd;
typedef sd sd4 __attribute__((aligned(4)));
typedef union { double d; char c; } ud;
typedef ud ud4 __attribute__((aligned(4)));
struct tagged { double d; };
typedef struct tagged tagged4 __attribute__((aligned(4)));
union utagged { double d; char c; };
typedef union utagged utagged4 __attribute__((aligned(4)));
enum E { E_A = 1LL << 40 };
typedef enum E E2 __attribute__((aligned(2)));
typedef enum { F_A = 1LL << 40 } E4 __attribute__((aligned(4)));
typedef E2 E2l __attribute__((aligned(1)));
typedef enum E Ebig __attribute__((aligned(16)));

struct M { char c; ll x; };
struct N { char c; sd4 s; };
struct R { char c; long long v __attribute__((aligned(4))); };
struct S { char c; d4l y; };
struct T { char c; tagged4 t; };
struct U { char c; utagged4 u; };
struct V { char c; E2 e; };
struct W { char c; E4 e; };
struct X { char c; E2l e; };

[[cccc::test]] void test_lowers_a_typedef(void) {
    AssertEq(_Alignof(d4), 32);
    AssertEq(_Alignof(d4l), 8);
    AssertEq(_Alignof(ll), 4);
    AssertEq(_Alignof(ll_decl), 4);
    AssertEq(_Alignof(ll_c23), 4);
    AssertEq(_Alignof(ll2), 2);
    AssertEq(sizeof(ll), 8);
}

[[cccc::test]] void test_sibling_declarator_is_unaffected(void) {
    AssertEq(_Alignof(e4), 4);
    AssertEq(_Alignof(e8), 8);
}

[[cccc::test]] void test_largest_request_wins(void) {
    AssertEq(_Alignof(big), 16);
}

[[cccc::test]] void test_aggregates(void) {
    AssertEq(_Alignof(sd4), 4);
    AssertEq(sizeof(sd4), 8);
    AssertEq(_Alignof(ud4), 4);
    AssertEq(_Alignof(sd), 8);
}

[[cccc::test]] void test_layout(void) {
    AssertEq(sizeof(struct M), 12);
    AssertEq(offsetof(struct M, x), 4);
    AssertEq(sizeof(struct N), 12);
    AssertEq(offsetof(struct N, s), 4);
    AssertEq(offsetof(struct S, y), 8);
    AssertEq(sizeof(ll_arr), 24);
    AssertEq(_Alignof(ll_arr), 4);
}

[[cccc::test]] void test_member_only_raises(void) {
    AssertEq(offsetof(struct R, v), 8);
    AssertEq(sizeof(struct R), 16);
}

[[cccc::test]] void test_expressions(void) {
    ll        x = 1;
    long long y = 2;
    d4l       d = 1;
    AssertEq(__alignof__(x + x), 4);
    AssertEq(__alignof__(x + 1), 4);
    AssertEq(__alignof__(-x), 4);
    AssertEq(__alignof__((ll)y), 4);
    AssertEq(__alignof__(d + d), 8);
    AssertEq(__alignof__(x + y), 8);
    AssertEq(__alignof__(d + 1.0), 8);
}

[[cccc::test]] void test_values_still_work(void) {
    ll a[2] = {40, 2};
    AssertEq(a[0] + a[1], 42);
    sd4 s = {2.5};
    AssertEq((int)(s.d * 2), 5);
}

[[cccc::test]] void test_tagged_aggregates(void) {
    AssertEq(_Alignof(tagged4), 4);
    AssertEq(_Alignof(struct tagged), 8);
    AssertEq(_Alignof(utagged4), 4);
    AssertEq(_Alignof(union utagged), 8);
    AssertEq(offsetof(struct T, t), 4);
    AssertEq(sizeof(struct T), 12);
    AssertEq(offsetof(struct U, u), 4);
}

[[cccc::test]] void test_enums(void) {
    AssertEq(_Alignof(E2), 2);
    AssertEq(_Alignof(E4), 4);
    AssertEq(_Alignof(E2l), 1);
    AssertEq(_Alignof(Ebig), 16);
    AssertEq(_Alignof(enum E), 8);
    AssertEq(offsetof(struct V, e), 2);
    AssertEq(offsetof(struct W, e), 4);
    AssertEq(offsetof(struct X, e), 1);
}

[[cccc::test]] void test_enum_values(void) {
    E2 a = E_A;
    E4 b = F_A;
    AssertEq(a == E_A, 1);
    AssertEq(b == F_A, 1);
    AssertEq((long long)a + 2, (1LL << 40) + 2);
    AssertEq(__alignof__(a + 1), 8);
}

[[cccc::test]] void test_enum_promotion(void) {
    E2 a = E_A;
    AssertEq(__alignof__(+a), 8);
    AssertEq(__alignof__(-a), 8);
    AssertEq(__alignof__(~a), 8);
    AssertEq(__alignof__(a << 1), 8);
    AssertEq(__alignof__(1 << a), 4);
    AssertEq(+a, E_A);
    AssertEq(a << 1, E_A << 1);
    ll x = 1;
    AssertEq(__alignof__(+x), 4);
}

typedef struct { char c; } r1 __attribute__((aligned(16)));
typedef struct { char c; } plain1, r2 __attribute__((aligned(8))), *r2p;
typedef struct { char c; } r3 __attribute__((aligned(8))), plain2;
typedef r1 r1b __attribute__((aligned(32)));
typedef union { short s; char c; } ru __attribute__((aligned(16)));
typedef enum { RE_A = 3 } re __attribute__((aligned(16)));
typedef struct __attribute__((aligned(4))) { char c; } r4 __attribute__((aligned(16)));
typedef struct { int v[4]; } r16 __attribute__((aligned(16)));
struct raised { char c; r1 a; plain1 b; r2 d; };

static r2     global = {7};
static r16    array[2] = {{{1}}, {{2, 3}}};
static int    raised_param(r2 v, const r1 *p) { return v.c + p->c; }

[[cccc::test]] void test_raises_a_typedef(void) {
    AssertEq(_Alignof(r1), 16);
    AssertEq(sizeof(r1), 1);
    AssertEq(_Alignof(plain1), 1);
    AssertEq(_Alignof(r2), 8);
    AssertEq(_Alignof(r3), 8);
    AssertEq(_Alignof(plain2), 1);
    AssertEq(_Alignof(r1b), 32);
    AssertEq(sizeof(ru), 2);
    AssertEq(_Alignof(re), 16);
    AssertEq(sizeof(r4), 4);
    AssertEq(offsetof(struct raised, b), 17);
    AssertEq(offsetof(struct raised, d), 24);
}

[[cccc::test]] void test_raised_values(void) {
    typedef r1 local __attribute__((aligned(64)));
    r1            a = {1};
    plain1        b = {2};
    r3            c = {3};
    plain2        d = {4};
    r1b           e = {5};
    ru            u = {.s = 6};
    re            n = RE_A;
    r4            f = {8};
    local         g = {9};
    r2p           p = &b;
    struct raised s = {1, {2}, {3}, {4}};
    AssertEq(raised_param(global, &a), 8);
    AssertEq(b.c + c.c + d.c + e.c + u.s + n + f.c + g.c + p->c, 42);
    AssertEq(s.a.c + s.b.c + s.d.c, 9);
    AssertEq(array[1].v[1], 3);
}
