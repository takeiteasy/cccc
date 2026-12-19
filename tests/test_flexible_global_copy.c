// Expected return: 42
// Copying an initialised flexible-array struct copies sizeof(declared struct)
// bytes through assignment, return, comma, conditional and call arguments; the
// bytes after the struct stay untouched.

struct F {
    int       n;
    long long x;
    int       tail[];
};

struct F gf = {2, 5, {10, 20, 30}};

// Over 16 bytes: passed through a caller-side memory copy.
struct G {
    long long a, b, c;
    int       tail[];
};

struct G gg = {1, 2, 3, {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}};

[[gnu::noinline]] static long long sum_g(struct G s) {
    return s.a + s.b + s.c;
}

[[gnu::noinline]] static long long mid_g(int x, struct G s, int y) {
    return x + s.a + s.b + s.c + y;
}

struct F get(void) {
    return gf;
}

static int intact(long long *buf) {
    for (int i = 2; i < 8; i++)
        if (buf[i] != -1)
            return 0;
    return 1;
}

static void fill(long long *buf) {
    for (int i = 0; i < 8; i++)
        buf[i] = -1;
}

// Alone in its frame so the guard sits next to the outgoing argument copy.
[[gnu::noinline]] static int byval_args(void) {
    volatile long long guard[8];
    for (int i = 0; i < 8; i++)
        guard[i] = -1;
    long long r = sum_g(gg) + mid_g(1, gg, 1);
    for (int i = 0; i < 8; i++)
        if (guard[i] != -1)
            return 6;
    return r == 6 + 8 ? 0 : 7;
}

int main(void) {
    long long buf[8];
    struct F *p = (struct F *)buf;

    fill(buf);
    *p = gf;
    if (p->n != 2 || p->x != 5 || !intact(buf))
        return 1;

    fill(buf);
    *p = get();
    if (p->n != 2 || p->x != 5 || !intact(buf))
        return 2;

    fill(buf);
    *p = (0, gf);
    if (p->n != 2 || p->x != 5 || !intact(buf))
        return 3;

    int pick = buf[0] != 0;
    fill(buf);
    *p = pick ? gf : gf;
    if (p->n != 2 || p->x != 5 || !intact(buf))
        return 4;

    static struct F sf = {7, 9, {1, 2}};
    fill(buf);
    *p = sf;
    if (p->n != 7 || p->x != 9 || !intact(buf))
        return 5;

    int rc = byval_args();
    if (rc)
        return rc;
    return 42;
}
