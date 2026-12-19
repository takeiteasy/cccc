// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: <cccc/reflection.h> is comptime-only; use #pragma cccc comptime include <cccc/reflection.h>

#include <cccc/reflection.h>

int main(void) {
    return 42;
}
