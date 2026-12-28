// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: must return a pointer to the element

#include <cccc/operators.h>

typedef struct {
    int n;
} Num;

@operator("[]")
int f(Num, int);
int main(void) { return 42; }
