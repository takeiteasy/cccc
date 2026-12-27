// CCCC_VM_SKIP: vector arithmetic runs only in a native build
// Vector operations in the places an expression can stand.

typedef int       i4 __attribute__((vector_size(16)));
typedef unsigned  u4 __attribute__((vector_size(16)));
typedef float     f4 __attribute__((vector_size(16)));
typedef double    d2 __attribute__((vector_size(16)));
typedef long      l2 __attribute__((vector_size(16)));
typedef long long ll2 __attribute__((vector_size(16)));
typedef int       i2 __attribute__((vector_size(8)));

struct pair {
    i4  v;
    int n;
};

static int calls;
static int next(void) { return ++calls; }

static struct pair make(void) {
    return (struct pair){{5, 6, 7, 8}, 1};
}

#define CHECK(ok)                                                             \
    do {                                                                      \
        if (!(ok))                                                            \
            return __LINE__ & 31;                                             \
    } while (0)

static int types(void) {
    i4 a = {1, 2, 3, 4};
    u4 u = {1, 2, 3, 4};
    f4 f = {1, 2, 3, 4};
    _Static_assert(_Generic(a + 1, i4: 1, default: 0));
    _Static_assert(_Generic(a + u, i4: 1, default: 0));
    _Static_assert(_Generic(u + a, u4: 1, default: 0));
    _Static_assert(_Generic(f < f, i4: 1, default: 0));
    _Static_assert(sizeof(a + a) == 16);
    __auto_type b = a;
    b += 1;
    CHECK(a[0] == 1 && b[0] == 2);
    typeof(a * 2) c = a * 2;
    CHECK(c[3] == 8);
    CHECK((a + b)[2] == 7 && make().v[1] == 6);
    return 0;
}

// Mixed signs compare as unsigned, as ordinary ints do.
static int comparisons(void) {
    i4 negative = {-1, -1, 1, 1};
    u4 u        = {1, 2, 3, 4};
    i4 m        = negative < u;
    CHECK(m[0] == 0 && m[1] == 0 && m[2] == -1 && m[3] == -1);
    m = u > negative;
    CHECK(m[0] == 0 && m[3] == -1);
    m = negative >= u;
    CHECK(m[0] == -1 && m[3] == 0);

    d2  d = {1, 2}, e = {2, 1};
    l2  x = d < e;
    ll2 y = d < e;
    CHECK(x[0] == -1 && y[1] == 0);
    y = (d < e) & (e > d);
    CHECK(y[0] == -1);
    y = ~(d < e);
    CHECK(y[0] == 0 && y[1] == -1);
    y = (d < e) | y;
    CHECK(y[0] == -1 && y[1] == -1);
    u = (u > 2) & u;
    CHECK(u[0] == 0 && u[3] == 4);
    return 0;
}

static int casts(void) {
    f4   f    = {1, -2, 3, 4};
    i4   bits = (i4)f;
    CHECK(bits[0] == 0x3f800000);
    f = (f4)((i4)f & 0x7fffffff);
    CHECK(f[1] == 2);
    long packed = (long)(i2){1, 1};
    CHECK(packed == 0x100000001);
    CHECK(((i2)packed)[1] == 1);
    return 0;
}

static int lvalues(void) {
    i4 a = {1, 2, 3, 4}, b = {10, 20, 30, 40};
    CHECK((next() ? b : a)[0] == 10);
    calls     = 0;
    i4 arr[2] = {a, b};
    arr[next() - 1] += 1;
    CHECK(calls == 1 && arr[0][0] == 2);
    struct pair s = make(), *p = &s;
    s.v *= 2;
    s.v[1]++;
    CHECK(s.v[0] == 10 && s.v[1] == 13);
    i4 old = p->v++;
    CHECK(old[0] == 10 && p->v[0] == 11);
    a = b = a + 1;
    CHECK(b[1] == 3);
    b = ({ a - 1; });
    CHECK(b[3] == 4);

    // Adding 1 absorbs the first element.
    f4 tiny = {1e-20f, 3};
    f4 kept = tiny++;
    CHECK(kept[0] == 1e-20f && tiny[0] == 1 && tiny[1] == 4);
    return 0;
}

static int evaluation_order(void) {
    calls = 0;
    i4 r  = (i4){next(), next()} - (i4){next()};
    CHECK(r[0] == -2 && r[1] == 2);
    i4 v = {1, 1, 1, 1};
    r    = v + ({ v = v * 5; v; });
    CHECK(r[0] == 6);
    return 0;
}

static int atomics(void) {
    i4         a  = {1, 2, 3, 4};
    _Atomic i4 at = {1, 2, 3, 4};
    at += a;
    i4 r = at;
    CHECK(r[3] == 8);
    r = at++;
    CHECK(r[3] == 8);
    r = at;
    CHECK(r[3] == 9);
    return 0;
}

int main(void) {
    int (*const parts[])(void) = {types,   comparisons,      casts,
                                  lvalues, evaluation_order, atomics};
    for (int i = 0; i < 6; i++) {
        int line = parts[i]();
        if (line)
            return line;
    }
    return 42;
}
