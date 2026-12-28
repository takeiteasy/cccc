// CCCC_FLAGS: -Wformat
// CCCC_EXPECT_STDERR: format argument 1 expected type 'double'
// CCCC_EXPECT_STDERR: format argument 2 expected type 'char \*'
// A conversion with flags is still checked.
#include <stdio.h>

void wrong(char out[64]) {
    snprintf(out, 64, "%+.3f %-5s", 1, 2);
}

int main(void) {
    return 42;
}
