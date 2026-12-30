// CCCC_NATIVE_SKIP: VM-only safety check
// CCCC_FLAGS: --safety=uaf-keep
// A full heap takes back the blocks freed longest ago, also for calloc, realloc
// and aligned blocks, and refuses only what can never fit.
#include <stdint.h>
#include <stdlib.h>

enum { BIG = 1 << 20 };

int main(void) {
    for (int i = 0; i < 400; i++) {
        char *p = i % 4 == 0   ? malloc(BIG)
                  : i % 4 == 1 ? calloc(1, BIG)
                  : i % 4 == 2 ? realloc(NULL, BIG)
                               : aligned_alloc(64, BIG);
        if (!p)
            return 1;
        p[BIG - 1] = 1;
        free(p);
    }
    char *kept = malloc(16);
    kept[0]    = 41;
    if (malloc(SIZE_MAX / 4))
        return 2;
    return kept[0] + 1;
}
