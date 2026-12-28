// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: a new spelling takes infix, prefix or postfix after it

#include <cccc/operators.h>

typedef struct {
    int n;
} Num;

@operator("**.")
Num f(Num, Num);
int main(void) { return 42; }
