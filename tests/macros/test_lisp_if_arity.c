// An IF without an else arm is reported at the form.
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_lisp_if_arity\.c:10: .*
// CCCC_EXPECT_STDERR: error: IF takes 3 arguments
// CCCC_FLAGS: -Iexamples/ccccl/include/ccccl -Iexamples/ccccl/runtime -Iexamples/ccccl/src
// clang-format off: it does not understand backtick text.
#include "ccccl_comptime.c"

lisp```
    (define (f x) (if x x))```

int main(void) { return 42; }
