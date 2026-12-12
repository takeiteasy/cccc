// CCCC_FLAGS: --safety=stack,stack-errors
// Variables are live in their own scope, in loops, and across recursion.
static int depth(int n) {
    int local = n;
    if (n > 0)
        local += depth(n - 1);
    return local;
}

int main(void) {
    int total = 0;
    for (int i = 0; i < 5; i++) {
        int sq = i * i;
        total += sq;
    }
    return depth(4) == 10 && total == 30 ? 42 : 1;
}
