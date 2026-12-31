// CCCC_FLAGS: --testing

// Suite: a body quoted outside WithFn(fn) whose blocks read fn's parameters.

#include <cccc/reflection.h>
#include <cccc/testing.h>
#pragma cccc suite begin "quoted_captures"

@comptime Obj *start(const char *name) {
    Obj *fn = MakeFunction(name, GetType("int"));
    FnAddParam(fn, "x", GetType("int"));
    PublishNode(fn);
    return fn;
}

@comptime void make_all(void) {
    Obj *fn = start("direct");
    FnSetBody(fn, Quote("{ int (^b)(int) = ^int(int a) { return a + $1; };"
                        "  return b(40); }",
                        MakeParamRef(fn, "x")));

    fn        = start("separate");
    Node *use = Quote("^int(int a) { return a + $1; }(40)",
                      MakeParamRef(fn, "x"));
    FnSetBody(fn, Quote("{ return $1; }", use));

    fn = start("inner");
    FnSetBody(fn, Quote("{ return ^int(int a) {"
                        "      return ^int(void) { return a + $1; }(); }(40); }",
                        MakeParamRef(fn, "x")));

    fn = start("two_uses");
    FnSetBody(fn, Quote("{ int r = ^int(int a) { return a + $1; }(20);"
                        "  r += ^int(int a) { return a + $2; }(18);"
                        "  return r; }",
                        MakeParamRef(fn, "x"), MakeParamRef(fn, "x")));

    fn = start("with_local");
    FnSetBody(fn, Quote("{ int k = 10; __block int seen = 0;"
                        "  ^{ seen = $1 + k; }();"
                        "  return seen + 30; }",
                        MakeParamRef(fn, "x")));

    fn = start("own_function");
    FnSetBody(fn, Quote("{ int f(int a) {"
                        "      int g(void) { return a; } return g() + 40; }"
                        "  return f($1); }",
                        MakeParamRef(fn, "x")));

    fn = start("known_function");
    WithFn(fn) {
        FnSetBody(fn, Quote("{ int k = $1; int f(int a) { return a + k; }"
                            "  return f(40); }",
                            MakeParamRef(fn, "x")));
    }
}
make_all();

[[cccc::test]] void test_direct(void) { AssertEq(direct(2), 42); }
[[cccc::test]] void test_separate(void) { AssertEq(separate(2), 42); }
[[cccc::test]] void test_inner(void) { AssertEq(inner(2), 42); }
[[cccc::test]] void test_two_uses(void) { AssertEq(two_uses(2), 42); }
[[cccc::test]] void test_with_local(void) { AssertEq(with_local(2), 42); }
[[cccc::test]] void test_own_function(void) { AssertEq(own_function(2), 42); }
[[cccc::test]] void test_known_function(void) {
    AssertEq(known_function(2), 42);
}

#pragma cccc suite end
