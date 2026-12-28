// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: \[\[cccc::operator\]\] is only allowed at file scope

#include <cccc/operators.h>

int main(void) {
    [[cccc::operator("<!>", infix, 105)]]
    int f(int, int);
    return 42;
}
