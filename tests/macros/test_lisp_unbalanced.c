// A stray ')' is reported at its place in the text.
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_lisp_unbalanced\.c:10: .*
// CCCC_EXPECT_STDERR: error: reader: unexpected '\)'
// CCCC_FLAGS: -Iexamples/ccccl/include/ccccl -Iexamples/ccccl/runtime -Iexamples/ccccl/src
// clang-format off: it does not understand backtick text.
#include "ccccl_comptime.c"

lisp```
    (define (f x) x))```

int main(void) { return 42; }
