// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: -c=native -o build/test_native_hostlayout_nonzero_error
// CCCC_EXPECT_STDERR: non-zero initializer of a host-owned
//
// A non-zero store into a host-owned type has no spelling in the host's layout.
#include <fenv.h>

int main(void) {
    fenv_t a[2] = {{1}};
    (void)a;
    return 42;
}
