// A QUOTE without an operand is reported at the form.
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_lisp_quote_arity\.c:10: .*
// CCCC_EXPECT_STDERR: error: QUOTE takes 1 argument
// CCCC_FLAGS: -Iexamples/ccccl/include/ccccl -Iexamples/ccccl/runtime -Iexamples/ccccl/src
// clang-format off: it does not understand backtick text.
#include "ccccl_comptime.c"

lisp```
    (define (f x) (quote))```

int main(void) { return 42; }
