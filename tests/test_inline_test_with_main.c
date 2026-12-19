// a [[cccc::test]] function alongside main with no --testing/cccc build
// flag. The attribute-position scan auto-injects testing.h (Assert* + the
// __builtin_assert_* runtime) so the file compiles, but the test itself is
// never run -- only main() executes. Also exercised by the native sub-suite,
// proving the test is left out of the native output and the program links.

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
