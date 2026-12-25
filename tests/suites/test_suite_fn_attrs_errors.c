// CCCC_NATIVE_SKIP: compile-error tests
#include <cccc/reflection.h>
#include <cccc/testing.h>

[[cccc::comptime(attribute("mark"))]] void mark(AttrTarget *t, ...) {
}

[[cccc::test(error = "undefined variable 'nowhere'")]]
void test_unknown_name(void) {
    @mark(nowhere) int f(int a);
}
