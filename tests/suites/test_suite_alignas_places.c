// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests

// Suite: where _Alignas is refused, though the aligned attribute may stand
// there.

#include <cccc/testing.h>
#include <stdalign.h>
#pragma cccc suite begin "alignas_places"

#define REFUSED(where)                                                         \
    [[cccc::test(error = "_Alignas is not allowed on " where)]]

REFUSED("a parameter") void test_parameter(void) {
    int f(_Alignas(32) int x);
}
REFUSED("a parameter") void test_parameter_after_the_type(void) {
    int f(int _Alignas(32) x);
}
REFUSED("a parameter") void test_parameter_without_a_name(void) {
    int (*p)(_Alignas(32) int);
}
REFUSED("a parameter") void test_zero(void) { int f(_Alignas(0) int x); }
REFUSED("a parameter") void test_alignas_macro(void) {
    int f(alignas(32) int x);
}
REFUSED("a parameter") void test_nested_function(void) {
    int f(_Alignas(32) int x) { return x; }
}
REFUSED("a parameter") void test_old_style(void) {
    int f(x) _Alignas(32) int x; { return x; }
}
REFUSED("a parameter") void test_block(void) {
    int (^b)(int) = ^int(_Alignas(32) int x) { return x; };
}
REFUSED("a typedef") void test_typedef(void) { typedef _Alignas(16) int T; }
REFUSED("a typedef") void test_typedef_before(void) {
    _Alignas(16) typedef int T;
}
REFUSED("a function") void test_function(void) { _Alignas(16) int f(void); }
REFUSED("a function") void test_function_among_variables(void) {
    _Alignas(16) int x, f(void);
}
REFUSED("a function") void test_function_of_a_typedef(void) {
    typedef int   F(void);
    _Alignas(16) F f;
}
REFUSED("a register variable") void test_register(void) {
    register _Alignas(16) int r = 1;
}
REFUSED("a register variable") void test_register_in_for(void) {
    for (register _Alignas(16) int i = 0; i < 1; i++)
        ;
}

typedef int Wide __attribute__((aligned(16)));
int         apart(void) __attribute__((aligned(16)));
int         apart(void) { return 1; }

static int plain(int x __attribute__((aligned(32)))) { return x; }

[[cccc::test]] void test_aligned_attribute(void) {
    AssertEq((int)_Alignof(Wide), 16);
    AssertEq(plain(1), 1);
    AssertEq(apart(), 1);
}

[[cccc::test]] void test_pointer_to_function(void) {
    _Alignas(16) int (*p)(void) = apart;
    AssertEq((int)((unsigned long)&p % 16), 0);
    AssertEq(p(), 1);
}

[[cccc::test]] void test_member_of_a_typedef(void) {
    typedef struct { _Alignas(16) int x; } S;
    AssertEq((int)sizeof(S), 16);
}

#pragma cccc suite end
