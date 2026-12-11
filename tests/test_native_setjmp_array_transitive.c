// A jmp_buf array reached through a transitive header compiles under -c=native.
#include "fixtures/setjmp_transitive_1299_smoke.h"

static jmp_buf env[2];

static void unwind(void) {
    longjmp(env[1], 42);
}

int main(void) {
    int rv = setjmp(env[1]);
    if (rv == 0) {
        unwind();
        return 1;
    }
    return rv;
}
