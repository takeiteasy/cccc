// Only definitions are allowed in a lisp block.
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_lisp_toplevel_expr\.c:10: .*
// CCCC_EXPECT_STDERR: error: ccccl: only \(define \.\.\.\) is allowed at toplevel
// CCCC_FLAGS: -Iexamples/ccccl/include/ccccl -Iexamples/ccccl/runtime -Iexamples/ccccl/src
// clang-format off: it does not understand backtick text.
#include "ccccl_comptime.c"

lisp```
    (print 1)```

int main(void) { return 42; }
