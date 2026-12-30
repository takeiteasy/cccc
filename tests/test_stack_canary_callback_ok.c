// CCCC_FLAGS: --safety=stack-canaries
// A guest comparator called back from the host qsort has no VM caller.
#include <stdlib.h>

static int cmp(const void *a, const void *b) {
    return *(const int *)a - *(const int *)b;
}

int main(void) {
    int v[5] = {5, 3, 1, 4, 2};
    qsort(v, 5, sizeof v[0], cmp);
    for (int i = 0; i < 5; i++)
        if (v[i] != i + 1)
            return 1;
    return 42;
}
