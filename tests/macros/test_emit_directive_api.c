// CCCC_FLAGS: --emit=lowered -o /dev/stdout
// CCCC_EXPECT_STDOUT: #ifdef _WIN32.*int macro_body_emit\(void\);.*#endif
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
void gen(void) {
    EmitDirective("#ifdef _WIN32");
    Obj *fn = MakeFunction("macro_body_emit", GetType("int"));
    FnSetBody(fn, Quote("return 42;"));
    PublishNode(fn);
    EmitDirective("#endif");
}

gen();

int main(void) {
    return 42;
}
