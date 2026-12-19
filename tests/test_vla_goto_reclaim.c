// CCCC_NATIVE_SKIP: clang keeps a VLA's stack across a backward goto
//
// A backward goto to above a VLA declaration frees the earlier storage, and
// leaves the VLAs still in scope alone.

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

int main(void) {
    if (!backward_goto())
        return 1;
    if (!label_between())
        return 2;
    return 42;
}
