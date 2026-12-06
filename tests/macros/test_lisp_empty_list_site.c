// A () where a clause belongs is reported at its enclosing form, not at the
// start of the block.
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_lisp_empty_list_site\.c:12: .*
// CCCC_EXPECT_STDERR: error: COND clause must be \(test value\)
// CCCC_FLAGS: -Iexamples/ccccl/include/ccccl -Iexamples/ccccl/runtime -Iexamples/ccccl/src
// clang-format off: it does not understand backtick text.
#include "ccccl_comptime.c"

lisp```
    (define (f x)
      (cond ()))```

int main(void) { return 42; }
