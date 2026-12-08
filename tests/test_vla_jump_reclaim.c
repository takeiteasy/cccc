// A VLA declaration reached again by a switch or longjmp frees its earlier
// storage, and leaves the VLAs still in scope alone.
#include <setjmp.h>

#define N     100000
#define TIMES 100000

static int switch_in_loop(void) {
    int n = N, sum = 0;
    for (int i = 0; i < TIMES; i++) {
        switch (0) {
            case 0:;
                int v[n];
                v[0]  = 1;
                sum  += v[0];
                break;
        }
    }
    return sum == TIMES;
}

// A VLA left behind by `break` must not take a later, live one with it.
static int after_break(void) {
    int n = N;
    for (;;) {
        int gone[n];
        gone[0] = 1;
        break;
    }
    int live[n];
    live[n - 1] = 5;
    for (int i = 0; i < 3; i++) {
        int inner[n];
        inner[n - 1] = i;
    }
    return live[n - 1] == 5;
}

static int after_longjmp(void) {
    static jmp_buf      buf;
    static volatile int i;
    int                 n = N;
    i                     = 0;
    setjmp(buf);
    int v[n];
    v[0] = 1;
    if (++i < 10000)
        longjmp(buf, 1);
    return v[0] == 1;
}

int main(void) {
    if (!switch_in_loop())
        return 1;
    if (!after_break())
        return 2;
    if (!after_longjmp())
        return 3;
    return 22;
}
