// CCCC_FLAGS: --safety=stack-canaries
// A call followed by chained tail calls returns correctly with canaries alone: a
// tail call reuses its caller's frame and return address.
static int c(int v) {
    return v + 1;
}
static int b(int v) {
    return c(v);
}
static int a(int v) {
    return b(v);
}

int main(void) {
    int r = a(0);
    return r == 1 ? 42 : 1;
}
