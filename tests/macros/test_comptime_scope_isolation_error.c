// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: undefined variable 'PRIV'
// a #define inside one [[cccc::comptime]] function body must
// not leak into a sibling comptime function body.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] int fn_a(void) {
#define PRIV 9
    return PRIV;
}

[[cccc::comptime]]
void generate_result(void) {
    Obj *fn = MakeFunction("result", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral(PRIV)));
}

generate_result();

int main(void) {
    return result();
}
