// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: needs a function of 2 parameters

#include <cccc/operators.h>

typedef struct {
    int n;
} Num;

@operator("*")
Num f(Num);
int main(void) { return 42; }
