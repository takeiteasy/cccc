// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: nested function 'add' uses 'x' of the function around it, which is not known here
// A nested function quoted outside WithFn(fn) cannot reach fn's variables.
#include <cccc/reflection.h>

@comptime void make(void) {
    Obj *fn = MakeFunction("gen", GetType("int"));
    FnAddParam(fn, "x", GetType("int"));
    PublishNode(fn);
    FnSetBody(fn, Quote("{ int add(int a) { return a + $1; } return add(40); }",
                        MakeParamRef(fn, "x")));
}
make();

int main(void) { return gen(2); }
