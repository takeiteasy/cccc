#include <cccc/reflection.h>
#include <cccc/testing.h>

typedef struct { int a, b; } Pair;
typedef union { int a; float f; } Num;
struct Item { _Atomic Pair m; int k; };

[[cccc::comptime]]
Node *make_pair(Node *a, Node *b) {
    Node *items[2] = {a, b};
    return Quote("(_Atomic Pair){ $@1 }", NodeList(items, 2));
}

static int sum(_Atomic Pair *p) {
    Pair v = *p;
    return v.a * 10 + v.b;
}

#pragma cccc suite begin "atomic_init"

[[cccc::test(return = 42)]]
int locals(void) {
    int n = 2;
    _Atomic Pair l = {4, n};
    const _Atomic Pair c = {4, 2};
    volatile _Atomic Pair w = {4, 2};
    Pair vc = c, vw = w;
    Assert(vc.a == 4 && vc.b == 2 && vw.a == 4 && vw.b == 2);
    return sum(&l);
}

[[cccc::test(return = 42)]]
int unnamed_members_are_zero(void) {
    _Atomic Pair b = {.b = 2}, e = {};
    Assert(sum(&b) == 2 && sum(&e) == 0);
    return 42;
}

[[cccc::test(return = 42)]]
int unions(void) {
    _Atomic Num u = {42};
    _Atomic Num f = {.f = 1.5f};
    Num v = u, w = f;
    return w.f == 1.5f ? v.a : 1;
}

[[cccc::test(return = 42)]]
int arrays(void) {
    _Atomic Pair a[2] = {{1, 2}, {4, 2}};
    _Atomic Pair d[3] = {[1].b = 7};
    _Atomic Pair r[4] = {[0 ... 3] = {4, 2}};
    int n = 2;
    _Atomic Pair v[n] = {{1, 2}, {4, 2}};
    Assert(sum(&d[0]) == 0 && sum(&d[1]) == 7 && sum(&d[2]) == 0);
    Assert(sum(&r[0]) == 42 && sum(&r[3]) == 42 && sum(&v[1]) == 42);
    return sum(&a[1]);
}

[[cccc::test(return = 42)]]
int members(void) {
    struct Item braced = {{4, 2}, 1}, flat = {4, 2, 1};
    Assert(flat.k == 1 && sum(&flat.m) == 42);
    return sum(&braced.m);
}

[[cccc::test(return = 42)]]
int part_of_a_value_is_replaced(void) {
    Pair w = {4, 9};
    struct Item one = {.m = w, .m.b = 2};
    struct Item whole = {{9, 2}, 1};
    struct { struct Item i; int z; } two = {.i = whole, .i.m.a = 4};
    struct Item reset = {.m = {1, 2}, .m = {.b = 3}};
    Assert(sum(&one.m) == 42 && sum(&reset.m) == 3 && two.i.k == 1);
    return sum(&two.i.m);
}

[[cccc::test(return = 42)]]
int compound_literals(void) {
    _Atomic Pair *p = &(_Atomic Pair){4, 2};
    _Atomic Pair l;
    l = (_Atomic Pair){4, 2};
    Assert(sum(&l) == 42);
    return sum(p);
}

[[cccc::test(return = 42)]]
int spliced_values(void) {
    _Atomic Pair l;
    l = make_pair(4, 2);
    return sum(&l);
}

[[cccc::test(return = 42)]]
int in_a_loop(void) {
    int n = 0;
    for (int i = 0; i < 3; i++) {
        _Atomic Pair l = {.b = i};
        n += sum(&l);
    }
    return n == 3 ? 42 : 1;
}

#pragma cccc suite end
