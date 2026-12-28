// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: overloaded by ordinary functions, not comptime ones

#include <cccc/operators.h>

typedef struct {
    int n;
} Num;

@comptime(operator("+"))
Node *f(Node *a, Node *b) { return a; }
int main(void) { return 42; }
