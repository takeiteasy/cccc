// CCCC_FLAGS: --emit=lowered -o /dev/stdout
// CCCC_EXPECT_STDOUT: #ifdef _WIN32.*int generated_answer\(void\);.*#endif
// CCCC_REJECT_STDOUT: #endif.*int generated_answer\(void\);
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc emit begin
#include <stddef.h>
#pragma cccc emit end

[[cccc::comptime]]
void gen(void) {
    Obj *fn = MakeFunction("generated_answer", GetType("int"));
    FnSetBody(fn, Quote("return 42;"));
    PublishNode(fn);
}

#pragma cccc emit begin
#ifdef _WIN32
#pragma cccc emit end
gen();
#pragma cccc emit begin
#endif
#pragma cccc emit end

int main(void) {
    return 42;
}
