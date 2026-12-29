// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: delete needs a pointer to a struct or union; use free

#include <cccc/new.h>

int main(void) { void *p = 0; delete p; return 42; }
