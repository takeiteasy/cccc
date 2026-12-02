// An unknown function is reported at its use.
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_lisp_unbound\.c:10: .*
// CCCC_EXPECT_STDERR: error: unbound variable: NOPE
// CCCC_FLAGS: -Iexamples/ccccl/include/ccccl -Iexamples/ccccl/runtime -Iexamples/ccccl/src
// clang-format off: it does not understand backtick text.
#include "ccccl_comptime.c"

lisp```
    (define (f x) (nope x))```

int main(void) { return 42; }
