// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --comptime-allow=bogus
// CCCC_EXPECT_STDERR: --comptime-allow: unknown class 'bogus'
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#pragma cccc comptime end

[[cccc::comptime]]
int probe(void) {
    return 42;
}

[[cccc::comptime]]
void gen(void) {
    Obj *fn = MakeFunction("result", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral(probe())));
}

gen();

int main(void) {
    return result();
}
