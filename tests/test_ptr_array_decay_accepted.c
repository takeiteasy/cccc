// CCCC_REJECT_STDERR: warning|error
static int sum(const int *p, int n) {
    int s = 0;
    for (int i = 0; i < n; i++)
        s += p[i];
    return s;
}
static void use(const int (*m)[3]) { (void)m; }
static int f(int x) { return x; }

int main(void) {
    int           a[3] = {40, 1, 1};
    int           m[2][3] = {{0}};
    char         *s    = "literal";
    const char   *cs   = "literal";
    char          buf[4] = "abc";
    void         *v    = buf;
    int         (*fp)(int) = f;
    use(m);
    (void)s; (void)cs; (void)v;
    return fp(sum(a, 3)) == 42 ? 42 : 1;
}
