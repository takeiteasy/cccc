// CCCC_FLAGS: -3
// Each recursion level takes &local and uses it in its own frame: every activation has its own epoch, and nothing is dangling.
int sum(int n) {
    int  acc = 0;
    int *p   = &acc;
    if (n <= 0)
        return *p;
    *p = n + sum(n - 1);
    return *p;
}

int main(void) {
    return sum(15) == 120 ? 42 : 1;
}
