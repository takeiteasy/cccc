// CCCC_NATIVE_SKIP: memory poisoning is VM-only
// CCCC_FLAGS: --safety=poison
// CCCC_LEAKS_KEEP_VM_HEAP
// New blocks read back 0xCD, calloc still zeroes, freed blocks read back 0xDD,
// and realloc growth poisons only the new bytes.
#include <stdlib.h>

int main(void) {
    unsigned char *p = malloc(8);
    for (int i = 0; i < 8; i++)
        if (p[i] != 0xCD)
            return 1;
    p = realloc(p, 40);
    for (int i = 8; i < 40; i++)
        if (p[i] != 0xCD)
            return 2;

    unsigned char *z = calloc(1, 16);
    for (int i = 0; i < 16; i++)
        if (z[i] != 0)
            return 3;
    free(z);

    unsigned char *q = malloc(8);
    free(q);
    if (q[0] != 0xDD || q[7] != 0xDD) // read after free: poison pattern
        return 4;
    free(p);
    return 42;
}
