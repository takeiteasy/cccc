// A form with too many operands is reported at the form.
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_lisp_arity_extra\.c:10: .*
// CCCC_EXPECT_STDERR: error: CAR takes 1 argument
// CCCC_FLAGS: -Iexamples/ccccl/include/ccccl -Iexamples/ccccl/runtime -Iexamples/ccccl/src
// clang-format off: it does not understand backtick text.
#include "ccccl_comptime.c"

lisp```
    (define (f x) (car x x))```

int main(void) { return 42; }
