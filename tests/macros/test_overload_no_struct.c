// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: needs a parameter that is a struct or union

#include <cccc/operators.h>

typedef struct {
    int n;
} Num;

@operator("+")
int f(int, int);
int main(void) { return 42; }
