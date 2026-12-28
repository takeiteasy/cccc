// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: operator "<=>" must return a signed integer

#include <cccc/operators.h>

typedef struct {
    int v;
} Num;

@operator("<=>") unsigned compare(Num a, Num b) { return a.v - b.v; }

int main(void) { return 0; }
