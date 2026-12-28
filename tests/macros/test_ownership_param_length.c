// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: only a member takes a length, @owned\(n\)
#include <cccc/ownership.h>

void take(int *p @owned(n), int n);

int main(void) { return 0; }
