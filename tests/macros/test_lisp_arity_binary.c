// A binary operator with one operand is reported at the form.
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_lisp_arity_binary\.c:10: .*
// CCCC_EXPECT_STDERR: error: CONS takes 2 arguments
// CCCC_FLAGS: -Iexamples/ccccl/include/ccccl -Iexamples/ccccl/runtime -Iexamples/ccccl/src
// clang-format off: it does not understand backtick text.
#include "ccccl_comptime.c"

lisp```
    (define (f x) (cons x))```

int main(void) { return 42; }
