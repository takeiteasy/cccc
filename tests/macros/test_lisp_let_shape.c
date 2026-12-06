// A LET binding without an init is reported at the binding.
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_lisp_let_shape\.c:10: .*
// CCCC_EXPECT_STDERR: error: LET binding must be \(name init\)
// CCCC_FLAGS: -Iexamples/ccccl/include/ccccl -Iexamples/ccccl/runtime -Iexamples/ccccl/src
// clang-format off: it does not understand backtick text.
#include "ccccl_comptime.c"

lisp```
    (define (f x) (let ((y)) y))```

int main(void) { return 42; }
