// A dotted parameter list is not a symbol parameter.
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_lisp_dotted_params\.c:10: .*
// CCCC_EXPECT_STDERR: error: parameter must be a symbol
// CCCC_FLAGS: -Iexamples/ccccl/include/ccccl -Iexamples/ccccl/runtime -Iexamples/ccccl/src
// clang-format off: it does not understand backtick text.
#include "ccccl_comptime.c"

lisp```
    (define (f . x) x)```

int main(void) { return 42; }
