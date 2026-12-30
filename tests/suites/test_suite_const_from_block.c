// Suite: a const variable takes its value from a statement expression or block.
#include <cccc/testing.h>

typedef struct { int a, b; } Pair;

#pragma cccc suite begin "const_from_block"

[[cccc::test]]
void test_statement_expression(void) {
    const int  k = ({ 42; });
    const int  l = ({ int z; z = k; z + 1; });
    const Pair p = ({ Pair q = {1, 2}; q.a = 3; q; });
    const Pair r = {({ const int z = 4; z; }), ({ l; })};
    constexpr int c = 5;
    AssertEq(k + l, 85);
    AssertEq(p.a * 10 + p.b, 32);
    AssertEq(r.a + r.b + c, 52);
}

[[cccc::test]]
void test_block_call(void) {
    const int k = ^{ return 42; }();
    const int l = ^(int n) { int z; z = n; return z + 1; }(k), m = ({ l; });
    AssertEq(l + m, 86);
}

#pragma cccc suite end
