// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: 'p' is used after it was handed on

#include <cccc/operators.h>
#include <cccc/safec.h>
#include <stdlib.h>

typedef struct {
    int n;
} Box;

@operator("<<")
int keep(Box b, int *@owned p) {
    free(p);
    return b.n;
}

int main(void) {
    int *@owned p = malloc(sizeof(int));
    if (!p)
        return 1;
    (Box){1} << p;
    return *p;
}
