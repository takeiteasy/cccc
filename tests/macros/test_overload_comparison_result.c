// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: must return an integer or bool

#include <cccc/operators.h>

typedef struct {
    int n;
} Num;

@operator("==")
Num f(Num, Num);
int main(void) { return 42; }
