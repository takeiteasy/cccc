// CCCC_FLAGS: --testing
// Names that C scopes keep apart and the flattened native output must too.
#include <cccc/reflection.h>
#include <cccc/testing.h>

#pragma cccc suite begin "hidden_names"

@comptime Node *add_forty(Node *v) {
    return Quote("({ int k = 40; int add(int a) { return a + k; } add($1); })", v);
}
@comptime Node *deep(Node *v) {
    return Quote("({ int k = 1; int outer(int a) { int inner(int b) { return b + k + a; } return inner(a * 10); } outer($1); })", v);
}

static int by_level(int level) { return add_forty(level) + add_forty(1); }

[[cccc::test]]
void test_quoted_nested_function(void) {
    int k = 2;
    AssertEq(add_forty(k), 42);
    AssertEq(add_forty(add_forty(k)), 82);
    AssertEq(deep(3), 34);
    AssertEq(by_level(2), 83);
    AssertEq(^int{ return add_forty(5); }(), 45);
}

#pragma cccc suite end
