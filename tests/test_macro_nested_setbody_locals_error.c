// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: error: FnSetBody: local 'a' was declared for
// function 'helper' while building it from inside function 'main'; wrap the
// call in WithFn\(helper\)
//
// A comptime call inside main() building helper() without WithFn(helper): the
// quoted locals land among main's own, so it is an error. The VM alone would
// run this correctly by luck, hence a diagnostic test.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *gen(void) {
    Obj *fn = MakeFunction("helper", GetType("int"));
    FnSetBody(fn, Quote("{ int a = 40; int b = 2; return a + b; }"));
    PublishNode(fn);
    return Quote("0");
}

int helper(void);

int main(void) {
    int x = 1;
    int y = gen();
    return helper() + x + y - 1;
}
