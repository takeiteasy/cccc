// CCCC_FLAGS: --emit=lowered -o /dev/stdout
// CCCC_EXPECT_STDOUT: #include <stdio\.h>
// CCCC_REJECT_STDOUT: reflection\.h
// CCCC_REJECT_STDOUT: Ctx
// Lowered output keeps the file's own include and drops comptime-only text.
#include <cccc/reflection.h>
#include <stdio.h>
#pragma cccc comptime begin
typedef int Ctx;
#pragma cccc comptime end

int main(void) {
    puts("hi");
    return 42;
}
