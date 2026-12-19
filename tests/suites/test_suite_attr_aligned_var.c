// CCCC_FLAGS: --testing

// Suite: aligned(N) on a variable sets its alignment, lowering it as well as
// raising it, and the request survives redeclaration. On a member it only
// raises.

#include <cccc/testing.h>
typedef long long ll __attribute__((aligned(4)));
typedef int i64 __attribute__((aligned(64)));

long long g_low __attribute__((aligned(2)));
__attribute__((aligned(2))) long long g_prefix;
long long g_both __attribute__((aligned(2))) __attribute__((aligned(4)));
long long g_arr[3] __attribute__((aligned(2)));
_Thread_local long long g_tls __attribute__((aligned(2)));
ll       g_ll __attribute__((aligned(2)));
ll       g_ll_plain;
i64      g_raised_typedef __attribute__((aligned(2)));
_Alignas(8) long long g_alignas __attribute__((aligned(2)));
long long g_high __attribute__((aligned(32)));

extern long long g_early;
long long        g_early __attribute__((aligned(2)));
long long        g_late __attribute__((aligned(2)));
extern long long g_late;
extern long long g_twice __attribute__((aligned(2)));
long long        g_twice __attribute__((aligned(4)));

struct R { char c; long long v __attribute__((aligned(4))); };

[[cccc::test]] void test_global_lowers(void) {
    AssertEq(_Alignof(g_low), 2);
    AssertEq(_Alignof(g_prefix), 2);
    AssertEq(_Alignof(g_arr), 2);
    AssertEq(_Alignof(g_tls), 2);
    AssertEq(sizeof(g_low), 8);
    AssertEq(sizeof(g_arr), 24);
}

[[cccc::test]] void test_largest_request_wins(void) {
    AssertEq(_Alignof(g_both), 4);
    AssertEq(_Alignof(g_alignas), 8);
    AssertEq(_Alignof(g_high), 32);
}

[[cccc::test]] void test_typedef_variable(void) {
    AssertEq(_Alignof(g_ll), 2);
    AssertEq(_Alignof(g_ll_plain), 4);
    AssertEq(_Alignof(g_raised_typedef), 2);
}

[[cccc::test]] void test_request_survives_redeclaration(void) {
    AssertEq(_Alignof(g_early), 2);
    AssertEq(_Alignof(g_late), 2);
    AssertEq(_Alignof(g_twice), 4);
}

[[cccc::test]] void test_type_is_unchanged(void) {
    AssertEq(_Alignof(long long), 8);
    AssertEq(_Alignof(__typeof__(g_low)), 8);
}

[[cccc::test]] void test_locals(void) {
    long long a __attribute__((aligned(2))), b;
    ll        c __attribute__((aligned(2)));
    __attribute__((aligned(2))) long long d;
    long long e[2] __attribute__((aligned(2)));
    static long long s __attribute__((aligned(2)));
    static char      raised __attribute__((aligned(32)));
    AssertEq(_Alignof(a), 2);
    AssertEq(_Alignof(b), 8);
    AssertEq(_Alignof(c), 2);
    AssertEq(_Alignof(d), 2);
    AssertEq(_Alignof(e), 2);
    AssertEq(_Alignof(s), 2);
    AssertEq(_Alignof(raised), 32);
    AssertEq((unsigned long)&raised % 32, 0);
}

[[cccc::test]] void test_values_still_work(void) {
    long long a __attribute__((aligned(2))) = 40;
    long long e[2] __attribute__((aligned(2))) = {1, 2};
    g_low = 2;
    AssertEq(a + g_low, 42);
    AssertEq(e[0] + e[1], 3);
}

[[cccc::test]] void test_member_only_raises(void) {
    AssertEq(__builtin_offsetof(struct R, v), 8);
}
