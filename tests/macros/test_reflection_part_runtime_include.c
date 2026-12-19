// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: <cccc/comptime/ast.h> is comptime-only

#include <cccc/comptime/ast.h>

int main(void) {
    return 42;
}
