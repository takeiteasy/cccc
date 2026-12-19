// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: unknown type name 'Ctx'
#include <cccc/reflection.h>
#pragma cccc comptime begin
typedef struct { int v; } Ctx;
#pragma cccc comptime end

int main(void) {
    Ctx c;
    return 42;
}
