// CCCC_FLAGS: --safety=cfi
// longjmp discards frames without running their exits; the shadow stack
// stays in step for the calls that follow.
#include <setjmp.h>

static jmp_buf env;

static void deep(int n) {
    if (n == 0)
        longjmp(env, 7);
    deep(n - 1);
}

static int after(int v) {
    return v + 1;
}

int main(void) {
    int r = setjmp(env);
    if (r == 0)
        deep(5);
    if (after(r) != 8)
        return 1;
    for (int i = 0; i < 3; i++) {
        if (setjmp(env) == 0)
            deep(2);
    }
    return after(41);
}
