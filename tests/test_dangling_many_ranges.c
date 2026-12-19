// CCCC_NATIVE_SKIP: VM-only safety check
// CCCC_FLAGS: --safety=dangling
// Every level of a deep recursion tags its own array, so far more ranges than
// the first allocation hold are live at once. An interior pointer into each
// is still found live after the deeper levels return.
static int walk(int n) {
    int a[4];
    for (int i = 0; i < 4; i++)
        a[i] = n + i;
    int *q = &a[n & 3];
    int  below = n < 300 ? walk(n + 1) : 0;
    return (*q == n + (n & 3) ? 1 : 0) + below;
}

int main(void) {
    return walk(0) == 301 ? 42 : 1;
}
