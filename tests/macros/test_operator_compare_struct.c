// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: invalid operands to <=>

#include <cccc/operators.h>

struct S { int x; };
int main(void) {
    struct S s = {1};
    return s <=> s;
}
