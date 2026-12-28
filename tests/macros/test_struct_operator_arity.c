// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: needs a function of 2 parameters

#include <cccc/methods.h>
#include <cccc/operators.h>
typedef struct N {
    int n;
    N operator*(N a);
} N;

int main(void) { return 0; }
