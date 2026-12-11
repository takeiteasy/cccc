static int h = 3;
static int t;
static int n;
static int bump(void) {
    return ++n;
}
static int counter(void) {
    static int c;
    return ++c;
}
static int pure(int x) {
    return x + 1;
}
