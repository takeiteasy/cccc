// CCCC_FLAGS: --testing
// `const` comptime variables are initialized like any other.

#include <cccc/reflection.h>
#include <cccc/testing.h>

#pragma cccc comptime begin
struct Pair {
    int a, b;
};
typedef struct Pair PairT;
static int twice(int n) { return n * 2; }
const int scalar             = 42;
static const int internal    = 42;
const int computed           = twice(21);
const struct Pair tagged     = {twice(1), 40};
const PairT named            = {twice(2), 38};
const int list[3]            = {1, 2, 39};
const char letter            = 'x';
#pragma cccc comptime end

[[cccc::comptime]] Node *sum(void) {
    int ok = scalar == 42 && internal == 42 && computed == 42 &&
             tagged.a + tagged.b == 42 && named.a + named.b == 42 &&
             list[0] + list[1] + list[2] == 42 && letter == 'x';
    return MakeIntLiteral(ok ? 42 : 1);
}

#pragma cccc suite begin "comptime_const"
[[cccc::test(return = 42)]]
int test_const_comptime_variables(void) {
    return sum();
}
#pragma cccc suite end
