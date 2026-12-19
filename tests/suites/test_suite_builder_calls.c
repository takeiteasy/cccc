// CCCC_FLAGS: --testing
// Calls built with MakeFuncCall are converted like written calls.

#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
#include <stdio.h>
#include <string.h>

struct P {
    int x, y;
};
typedef struct {
    int v;
} Anon;
union U {
    int   a;
    float b;
};

double scale(double x) {
    return x * 2;
}

struct P make_p(int a) {
    return (struct P){a, 2};
}

int p_x(struct P p) {
    return p.x;
}

int anon_v(Anon a) {
    return a.v;
}

int union_a(union U u) {
    return u.a;
}

[[cccc::comptime]] Node *store_scale(Node *dst, Node *x) {
    Node *args[1] = {x};
    return MakeAssign(dst, MakeFuncCall(MakeVarRef("scale"), args, 1));
}

[[cccc::comptime]] Node *store_p(Node *dst, Node *a) {
    Node *args[1] = {a};
    return MakeAssign(dst, MakeFuncCall(MakeVarRef("make_p"), args, 1));
}

[[cccc::comptime]] Node *store_float(Node *buf, Node *f) {
    Node *args[4] = {buf, MakeIntLiteral(32), MakeStringLiteral("%g"), f};
    return MakeFuncCall(MakeVarRef("snprintf"), args, 4);
}

[[cccc::comptime]] Node *call_p_x(Node *dst, Node *p) {
    Node *args[1] = {p};
    return MakeAssign(dst, MakeFuncCall(MakeVarRef("p_x"), args, 1));
}

[[cccc::comptime]] Node *call_anon_v(Node *dst, Node *a) {
    Node *args[1] = {a};
    return MakeAssign(dst, MakeFuncCall(MakeVarRef("anon_v"), args, 1));
}

[[cccc::comptime]] Node *call_union_a(Node *dst, Node *u) {
    Node *args[1] = {u};
    return MakeAssign(dst, MakeFuncCall(MakeVarRef("union_a"), args, 1));
}

[[cccc::test(return = 42)]]
int test_builder_int_argument_converts_to_double(void) {
    double r = 0;
    store_scale(r, 21);
    return (int)r;
}

[[cccc::test(return = 42)]]
int test_builder_float_promotes_through_ellipsis(void) {
    char  buf[32];
    float f = 1.5f;
    store_float(buf, f);
    return strcmp(buf, "1.5") == 0 ? 42 : 1;
}

[[cccc::test(return = 42)]]
int test_builder_struct_return(void) {
    struct P p;
    store_p(p, 40);
    return p.x + p.y;
}

[[cccc::test(return = 42)]]
int test_builder_const_struct_argument(void) {
    const struct P cp = {42, 0};
    int            r  = 0;
    call_p_x(r, cp);
    return r;
}

[[cccc::test(return = 42)]]
int test_builder_typedef_struct_argument(void) {
    Anon a = {42};
    int  r = 0;
    call_anon_v(r, a);
    return r;
}

[[cccc::test(return = 42)]]
int test_builder_union_argument(void) {
    union U u = {.a = 42};
    int     r = 0;
    call_union_a(r, u);
    return r;
}
