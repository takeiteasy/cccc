// CCCC_FLAGS: --testing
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

struct M { char c; ll x; };
struct N { char c; sd4 s; };
struct R { char c; long long v __attribute__((aligned(4))); };
struct S { char c; d4l y; };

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
