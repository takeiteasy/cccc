// A DEFINE with two body forms is reported at the define.
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_lisp_define_body\.c:10: .*
// CCCC_EXPECT_STDERR: error: expected \(define \(name params\.\.\.\) body\) at toplevel
// CCCC_FLAGS: -Iexamples/ccccl/include/ccccl -Iexamples/ccccl/runtime -Iexamples/ccccl/src
// clang-format off: it does not understand backtick text.
#include "ccccl_comptime.c"

lisp```
    (define (f x) x x)```

int main(void) { return 42; }
