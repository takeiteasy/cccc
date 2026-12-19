// A LAMBDA parameter that is not a symbol is reported at the parameter.
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_lisp_lambda_shape\.c:10: .*
// CCCC_EXPECT_STDERR: error: parameter must be a symbol
// CCCC_FLAGS: -Iexamples/ccccl/include/ccccl -Iexamples/ccccl/runtime -Iexamples/ccccl/src
// clang-format off: it does not understand backtick text.
#include "ccccl_comptime.c"

lisp```
    (define (f x) (lambda (1) 1))```

int main(void) { return 42; }
