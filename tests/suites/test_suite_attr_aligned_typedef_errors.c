// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests

// Suite: aligned on a typedef of a type whose body is not yet known.

#include <cccc/testing.h>
struct later;
enum fixed : long long;

[[cccc::test(expect_compile_error = true,
             error = "aligned on a typedef of an incomplete type")]]
void test_incomplete_struct(void) {
    typedef struct later l4 __attribute__((aligned(4)));
}

[[cccc::test(expect_compile_error = true,
             error = "aligned on a typedef of an incomplete type")]]
void test_incomplete_enum(void) {
    typedef enum fixed f2 __attribute__((aligned(2)));
}
