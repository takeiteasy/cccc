// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: @content is for members
#include <cccc/ownership.h>

void take(int *p @content);

int main(void) { return 0; }
