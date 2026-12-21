// CCCC_FLAGS: -ffreestanding
// CCCC_NATIVE_SKIP: the host linker supplies library functions
// Comptime code keeps the library; the runtime program does not.
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
#include <stdio.h>
#include <string.h>
#pragma cccc comptime end

[[cccc::comptime]]
void gen(void) {
    char buf[32];
    snprintf(buf, sizeof buf, "n=%d", 12345);
    Obj *fn = MakeFunction("length", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral((int)strlen(buf))));
}

gen();

int main(void) {
    return length() == 7 ? 42 : 1;
}
