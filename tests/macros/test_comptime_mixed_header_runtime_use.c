// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: unknown type name 'MixedCtx'
#include "comptime_mixed_header.h"

int main(void) {
    MixedCtx c = 0;
    return c + 42;
}
