// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: comptime call to 'getenv' denied \(class process\); pass --comptime-allow=process
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#pragma cccc comptime end

[[cccc::comptime]]
int probe(void) {
    return getenv("PATH") ? 42 : 42;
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
