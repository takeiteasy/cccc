// A LABEL without a LAMBDA is reported at its second operand.
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_lisp_label_shape\.c:10: .*
// CCCC_EXPECT_STDERR: error: LABEL takes \(LAMBDA \(params\) body\)
// CCCC_FLAGS: -Iexamples/ccccl/include/ccccl -Iexamples/ccccl/runtime -Iexamples/ccccl/src
// clang-format off: it does not understand backtick text.
#include "ccccl_comptime.c"

lisp```
    (define (f x) (label g x))```

int main(void) { return 42; }
