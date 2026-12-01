// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --comptime-allow=fs
// CCCC_EXPECT_STDERR: comptime call to 'system' denied \(class process\)
#pragma cccc comptime begin
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#pragma cccc comptime end

[[cccc::comptime]]
int probe(void) {
    return system("true") + 42;
}

[[cccc::comptime]]
void gen(void) {
    Obj *fn = MakeFunction("result", GetType("int"));
    FunctionSetBody(fn, MakeReturn(MakeIntLiteral(probe())));
}

gen();

int main(void) {
    return result();
}
