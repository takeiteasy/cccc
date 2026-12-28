// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: needs a function of 1 or 2 parameters

#include <cccc/operators.h>

typedef struct {
    int n;
} Num;

@operator("+")
Num f(Num, Num, Num);
int main(void) { return 42; }
