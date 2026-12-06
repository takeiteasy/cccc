// A COND clause without a value is reported at the clause.
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_lisp_cond_shape\.c:10: .*
// CCCC_EXPECT_STDERR: error: COND clause must be \(test value\)
// CCCC_FLAGS: -Iexamples/ccccl/include/ccccl -Iexamples/ccccl/runtime -Iexamples/ccccl/src
// clang-format off: it does not understand backtick text.
#include "ccccl_comptime.c"

lisp```
    (define (f x) (cond (x)))```

int main(void) { return 42; }
