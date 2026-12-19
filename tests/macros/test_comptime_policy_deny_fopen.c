// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: comptime call to 'fopen' denied \(class fs\); pass --comptime-allow=fs
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#pragma cccc comptime end

[[cccc::comptime]]
int probe(void) {
    FILE *f = fopen("/dev/null", "r");
    if (f)
        fclose(f);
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
