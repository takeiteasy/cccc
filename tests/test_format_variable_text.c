// CCCC_FLAGS: -Wall
// CCCC_REJECT_STDERR: warning:
// CCCC_EXPECT_STDOUT: 7
// The text of a pointer or a writable array is not known while compiling.
#include <stdio.h>

char             *pointer    = "%d\n";
const char *const constant   = "%d\n";
char              writable[] = "%d %d\n";

int main(void) {
    writable[2] = '\n';
    writable[3] = 0;
    printf(pointer, 7);
    printf(constant, 7);
    printf(writable, 7);
    return 42;
}
