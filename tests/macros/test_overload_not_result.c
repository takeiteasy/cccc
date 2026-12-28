// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: must return a scalar

#include <cccc/operators.h>

typedef struct {
    int n;
} Num;

@operator("!")
Num f(Num);
int main(void) { return 42; }
