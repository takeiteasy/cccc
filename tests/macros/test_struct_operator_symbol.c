// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: this operator cannot be overloaded

#include <cccc/methods.h>
#include <cccc/operators.h>
typedef struct N {
    int n;
    int operator&&(N a, N b);
} N;

int main(void) { return 0; }
