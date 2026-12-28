// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: operator "&&" cannot be overloaded

#include <cccc/operators.h>

typedef struct {
    int n;
} Num;

@operator("&&")
int f(Num, Num);
int main(void) { return 42; }
