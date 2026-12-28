// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: already defined for these operands, by .f

#include <cccc/operators.h>

typedef struct {
    int n;
} Num;

@operator("+")
Num f(Num, Num);
@operator("+")
Num g(const Num *, Num);
int main(void) { return 42; }
