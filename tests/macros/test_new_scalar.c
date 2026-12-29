// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: new needs a struct or union value

#include <cccc/new.h>

int main(void) { return !new 5; }
