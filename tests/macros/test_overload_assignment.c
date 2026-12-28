// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: it uses the function of the operator before its =

#include <cccc/operators.h>

typedef struct {
    int n;
} Num;

@operator("+=")
Num f(Num, Num);
int main(void) { return 42; }
