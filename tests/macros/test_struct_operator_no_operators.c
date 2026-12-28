// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: an operator in a struct or union needs #include <cccc/operators.h>

#include <cccc/methods.h>
typedef struct N {
    int n;
    N operator+(N a, N b);
} N;

int main(void) { return 0; }
