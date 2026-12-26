// CCCC_FLAGS: --testing -3
// CCCC_NATIVE_SKIP: --safety is VM-only
// Members of a packed struct accessed by name need only the struct's alignment.
#include <cccc/testing.h>

struct inner { int x; short y; };

struct [[gnu::packed]] P {
    char         c;
    int          i;
    double       d;
    int          a[3];
    struct inner in;
    int          low : 5, high : 20;
    _Bool        on;
};

static struct P g;

_Static_assert(_Alignof(struct P) == 1 && __builtin_offsetof(struct P, i) == 1);

static int through(struct P *q) {
    q->i   = 1;
    q->i  += 2;
    q->i++;
    ++q->d;
    q->a[1]  = 3;
    q->a[1] *= 2;
    q->in.x  = 7;
    q->in.y--;
    q->low  = 3;
    q->high += 4;
    q->on++;
    return q->i + (int)q->d + q->a[1] + q->in.x + q->low + q->high + q->on;
}

[[cccc::test]]
void by_pointer(void) {
    struct P p = {0};
    AssertEq(through(&p), 26);
    AssertEq(p.in.y, -1);
}

[[cccc::test]]
void global(void) {
    g   = (struct P){0};
    g.i = 5;
    g.i <<= 1;
    struct P copy = g;
    AssertEq(copy.i + through(&g), 36);
}

[[cccc::test]]
void array_of_structs(void) {
    struct P  v[2] = {0}, *p = v;
    p[1].i = 40;
    p[1].a[2] += 2;
    for (int i = 0; i < 2; i++)
        p[0].a[i] = *(p[1].a + i);
    AssertEq(p[1].i + p[1].a[2], 42);
}
