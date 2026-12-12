// CCCC_NATIVE_SKIP: heap canaries are VM-only
// CCCC_FLAGS: --safety=heap-canaries
// CCCC_REJECT_STDOUT: CANARY
// Writes up to the last requested byte, through realloc growth and shrink,
// leave the canary intact; so do aligned_alloc and calloc blocks.
#include <stdlib.h>
#include <string.h>

int main(void) {
    char *p = malloc(10);
    memset(p, 1, 10);
    p = realloc(p, 100);
    memset(p, 2, 100);
    p = realloc(p, 5);
    memset(p, 3, 5);
    free(p);

    int *q = calloc(4, sizeof *q);
    for (int i = 0; i < 4; i++)
        q[i] = i;
    free(q);

    char *a = aligned_alloc(64, 128);
    memset(a, 4, 128);
    free(a);
    return 42;
}
