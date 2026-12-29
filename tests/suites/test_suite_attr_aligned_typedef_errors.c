// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests

// Suite: invalid uses of aligned typedefs.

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

[[cccc::test(error = "size of array element is not a multiple of its alignment")]]
void test_array_of_aligned_int(void) {
    typedef int I __attribute__((aligned(16)));
    I a[2];
}

[[cccc::test(error = "size of array element is not a multiple of its alignment")]]
void test_array_of_aligned_struct(void) {
    // The element can be larger than its alignment and still have a bad stride.
    typedef struct { int x[6]; } S __attribute__((aligned(16)));
    S a[2];
}
