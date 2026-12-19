// CCCC_NATIVE_SKIP: --testing=native supplies its own main()
// CCCC_FLAGS: --testing
// CCCC_EXPECT_STDOUT: ^ok 1 - add_works
// Not run natively: this file defines its own main(), which --testing=native
// (the native pass for a --testing test) always
// rejects -- the generated harness supplies its own main() (src/cccc/main.c);
// unrelated to, see test_inline_test_with_main.c's own native leg for
// the assert-runtime-links coverage instead.
//
// same file as test_inline_test_with_main.c, run under --testing:
// the inline [[cccc::test]] is discovered and actually executed (TAP "ok 1"),
// proving auto-injection is not merely cosmetic -- the test really runs.

#include <cccc/testing.h>
#include <stdio.h>

int add(int a, int b) {
    return a + b;
}

int main(void) {
    printf("%d\n", add(2, 3));
    return 42;
}

[[cccc::test]] void add_works(void) {
    AssertEq(add(2, 3), 5);
}
