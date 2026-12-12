// CCCC_FLAGS: -3
// CCCC_REJECT_STDOUT: MEMORY LEAK DETECTED
// A real allocation handed back through a `void **out` parameter and then
// freed must not report as leaked. The out-parameter locals are written
// through their address, so reading them is not an uninitialised read; the
// false trap used to abort the program before `free` ran, and teardown then
// reported the live block. The exit code alone can't see this symptom.
#include <stdlib.h>

static void mk(void **out, int *found) {
    *out   = malloc(40);
    *found = 1;
}

int main(void) {
    void *p;
    int   found;
    mk(&p, &found);
    if (!found)
        return 1;
    free(p);
    return 42;
}
