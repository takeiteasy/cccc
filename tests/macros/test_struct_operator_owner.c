// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: needs a parameter of that type or a pointer to it

#include <cccc/methods.h>
#include <cccc/operators.h>
struct O { int x; };
typedef struct N {
    int n;
    int operator+(struct O a, int b);
} N;

int main(void) { return 0; }
