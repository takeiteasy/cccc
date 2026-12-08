// CCCC_NATIVE_SKIP: clang keeps a VLA's stack across a backward goto
//
// A VLA declaration reached again by a jump frees its earlier storage, and
// leaves the VLAs still in scope alone.
#include <setjmp.h>

#define N     100000
#define TIMES 100000

static int backward_goto(void) {
    int i = 0, n = N;
    int outer[n];
    outer[n - 1] = 7;
again:;
    int v[n];
    v[n - 1] = i;
    if (++i < TIMES)
        goto again;
    return outer[n - 1] == 7 && v[n - 1] == TIMES - 1;
}

static int label_between(void) {
    int i = 0, n = N;
    int a[n];
    a[0] = 3;
again:;
    int b[n];
    b[0] = a[0];
    if (++i < TIMES)
        goto again;
    return a[0] == 3 && b[0] == 3;
}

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
    if (!backward_goto())
        return 1;
    if (!label_between())
        return 2;
    if (!switch_in_loop())
        return 3;
    if (!after_break())
        return 4;
    if (!after_longjmp())
        return 5;
    return 42;
}
