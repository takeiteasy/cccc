// A VLA declared directly after a label stays in scope, and its storage is
// reclaimed when the enclosing block is left.

int main(void) {
    int n   = 100000;
    int sum = 0;
    for (int i = 0; i < 100000; i++) {
    l:
        int v[n];
        v[n - 1]  = 1;
        sum      += v[n - 1];
    }
    switch (n) {
        default:
            int w[n];
            w[0] = 42;
            return sum == n ? w[0] : 1;
    }
}
