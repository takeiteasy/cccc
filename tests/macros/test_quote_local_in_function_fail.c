// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: local 't' was declared for function 'helper' while
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] Node *gen(void) {
    Node *body = Quote("{ int t = 4; return t; }");
    Obj  *fn   = MakeFunction("helper", GetType("int"));
    WithFn(fn) { FnSetBody(fn, body); }
    PublishNode(fn);
    return Quote("0");
}

int helper(void);

int main(void) {
    int y = gen();
    return helper() + y;
}
