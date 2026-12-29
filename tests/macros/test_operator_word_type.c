// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: 'twice' takes a value, not a type

#include <cccc/operators.h>

[[cccc::operator("twice", prefix)]]
static int f(int a) { return a * 2; }
int main(void) { return twice int; }
