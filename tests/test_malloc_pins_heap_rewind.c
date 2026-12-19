// A malloc'd block made while a VLA is live must survive that VLA's block
// exit and later VLA churn. Declares a VLA, then mallocs, then lets the VLA's
// block exit (HREL frees the VLA's storage only), then does substantial
// further VLA churn. If a block-exit free reached the malloc'd block, a later
// VLA allocation would reuse and corrupt its bytes, so this reads m back only
// *after* the churn.
#include <stdlib.h>

static void churn_vlas(void) {
    // Deliberately much larger than u+m's combined footprint below, so a VLA
    // that reused m's bytes would overwrite them. Every element is written
    // (not just the endpoints): a partial write could leave m's still-live
    // values in place by accident and mask the bug this test exists to catch.
    int k = 256;
    for (int i = 0; i < 50; i++) {
        int v[k];
        for (int j = 0; j < k; j++)
            v[j] = -1;
        if (v[0] != -1 || v[k - 1] != -1)
            __builtin_trap();
    }
}

int main(void) {
    int  k = 4;
    int *m;
    {
        int u[k]; // triggers this block's HMRK/HREL
        u[0] = 1;
        m    = malloc(sizeof(int) * 4);
        if (!m)
            return 1;
        m[0] = 10;
        m[1] = 20;
        m[2] = 30;
        m[3] = 40;
    } // HREL frees u's block, never m's

    for (int i = 0; i < 50; i++)
        churn_vlas();

    int sum = m[0] + m[1] + m[2] + m[3];
    free(m);
    return sum == 100 ? 42 : 1;
}
