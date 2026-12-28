// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: needs a struct or union as its first parameter

#include <cccc/operators.h>

typedef struct {
    int n;
} Num;

@operator("[]")
int *f(int, Num);
int main(void) { return 42; }
