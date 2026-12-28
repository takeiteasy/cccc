// Comptime calls in a block of a Quote template expand after Quote returned.

#include <cccc/operators.h>
#include <cccc/reflection.h>
#include <cccc/testing.h>

@comptime Node *one(void) { return Quote("1"); }

@comptime Node *plus_one(Node *a) {
    return Quote("({ int k = $1; { k = k + one(); } k; })", a);
}

@comptime void generate(void) {
    Obj *calls = MakeFunction("calls", GetType("int"));
    WithFn(calls)
        FnSetBody(calls, Quote("{ int z = 40; { return plus_one(z) + one(); } }"));
    Obj *compares = MakeFunction("compares", GetType("int"));
    WithFn(compares)
        FnSetBody(compares, Quote("{ int z = 40; { return z + (2 <=> 1); } }"));
}
generate();

@test void test_calls_in_a_block(void) {
    AssertEq(calls(), 42);
    AssertEq(compares(), 41);
}

@test void test_calls_in_an_expression(void) {
    int n = 5;
    AssertEq(plus_one(plus_one(n)), 7);
}
