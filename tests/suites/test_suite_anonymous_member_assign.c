#include <cccc/testing.h>

typedef struct {
    char c;
    struct {
        short s;
        int   i;
        struct {
            char deep;
            long l;
        };
        unsigned f : 3, g : 5;
    };
    union {
        int  u;
        char k;
    };
} Outer;

static Outer fresh(void) {
    return (Outer){1, {2, 3, {4, 5}, 6, 7}, {8}};
}

@test void compound_assignment() {
    Outer b = fresh();
    b.i += 10;
    b.s *= 3;
    b.l -= 2;
    b.u <<= 1;
    AssertEq(b.c, 1);
    AssertEq(b.s, 6);
    AssertEq(b.i, 13);
    AssertEq(b.deep, 4);
    AssertEq(b.l, 3);
    AssertEq(b.u, 16);
}

@test void increment_through_a_pointer() {
    Outer  b = fresh();
    Outer *p = &b;
    int    old = p->i++;
    --p->deep;
    p->f++;
    p->g -= 2;
    AssertEq(old, 3);
    AssertEq(b.i, 4);
    AssertEq(b.deep, 3);
    AssertEq(b.f, 7);
    AssertEq(b.g, 5);
    AssertEq(b.c, 1);
}

@test void array_element_is_evaluated_once() {
    Outer a[2] = {fresh(), fresh()};
    int   n    = 0;
    a[n++].i += 5;
    AssertEq(n, 1);
    AssertEq(a[0].i, 8);
    AssertEq(a[1].i, 3);
}

@test void compound_literal() {
    AssertEq(((Outer){1, {2, 3}}).i += 4, 7);
}
