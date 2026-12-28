// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: 'p': bounds need

#include <cccc/checked.h>
#include <cccc/operators.h>

typedef struct {
    int v;
} Num;

@operator("+") int add(Num a, int *@count(2) p) { return a.v + p[1]; }

int main(void) { return 0; }
