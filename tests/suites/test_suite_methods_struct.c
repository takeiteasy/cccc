// CCCC_FLAGS: --testing
// Functions written in the body of a struct or union.

#include <cccc/methods.h>
#include <cccc/testing.h>

typedef struct Vec2 {
    int x, y;
    int len(const Vec2 *self) { return self->x + self->y; }
    int four_times(const struct Vec2 *self) { return self->twice() * 2; }
    int twice(const Vec2 *self) { return self->len() * 2 + self->later * 0; }
    int elsewhere(Vec2 *self, int k);
    int first(Vec2 v) { return v.x; }
    int width(const Vec2 *self) { return sizeof(Vec2); }
    inline int inl(Vec2 *self) { return self->x * 10; }
    [[nodiscard]] typeof(1) attr(Vec2 *self) __attribute__((noinline)) {
        return self->y;
    }
    int (*cb)(int);
    unsigned later : 3, : 0;
    char tag[4] __attribute__((aligned(4)));
} Vec2;
int Vec2_elsewhere(Vec2 *self, int k) { return self->x * k; }

typedef struct {
    int a;
    int get(Anon *self) { return self->a; }
} Anon;
// Methods of a struct and of one inside it call each other, in either order.
struct Outer {
    int first(struct Outer *o) { return o->in.id() + o->last(); }
    struct Nested {
        int x;
        struct Outer *out;
        int id(struct Nested *n) { return n->x; }
        int back(struct Nested *n) { return n->out->first(); }
    } in;
    int last(struct Outer *o) { return o->in.id(); }
};
typedef int Number;
struct Inside {
    int v;
};
[[cccc::comptime]] Node *four(void) { return MakeIntLiteral(4); }
struct Bits {
    unsigned a : four();
    unsigned b : 2;
    Number (n);
    const Number (m);
    struct Inside (t);
    alignas(8) Number (o);
    typeof(int) typed(struct Bits *b) { return b->t.v; }
    int get(struct Bits *b) { return b->a; }
};
struct Tagged {
    int v;
    int val(struct Tagged *t) { return t->v; }
    struct Inner {
        int n;
        int id(struct Inner *s) { return s->n + 100; }
    } inner;
};
union Pun {
    int i;
    int geti(union Pun *u) { return u->i; }
    float f;
};
// The typedef's name comes before the tag's.
typedef struct Tag {
    int n;
    int get(struct Tag *s) { return s->n; }
} Alias;

[[cccc::test(return = 42)]] int test_calls(void) {
    Vec2 v = {3, 4}, *p = &v;
    if (v.len() != 7 || p->len() != 7 || v.first() != 3 || v.inl() != 30)
        return 1;
    return v.four_times() == 28 && v.elsewhere(5) == 15 && v.attr() == 4 ? 42
                                                                         : 2;
}

[[cccc::test(return = 42)]] int test_functions_keep_their_names(void) {
    Vec2 v                 = {3, 4};
    int (*f)(const Vec2 *) = Vec2_len;
    Alias a                = {5};
    return f(&v) == 7 && Alias_get(&a) == 5 ? 42 : 1;
}

[[cccc::test(return = 42)]] int test_layout_is_unchanged(void) {
    struct Plain {
        int x, y;
        int (*cb)(int);
        unsigned later : 3, : 0;
        char     tag[4] __attribute__((aligned(4)));
    };
    Vec2 v = {1, 2};
    return sizeof(Vec2) == sizeof(struct Plain) && v.width() == sizeof(Vec2)
               ? 42
               : 1;
}

[[cccc::test(return = 42)]] int test_names_of_structs(void) {
    Anon          a = {1};
    struct Tagged t = {2, {3}};
    union Pun     u = {4};
    return a.get() == 1 && t.val() == 2 && t.inner.id() == 103 && u.geti() == 4
               ? 42
               : 1;
}

[[cccc::test(return = 42)]] int test_nested_structs_call_each_other(void) {
    struct Outer o = {{21}};
    o.in.out       = &o;
    return o.in.back();
}

[[cccc::test(return = 42)]] int test_members_that_look_like_functions(void) {
    struct Bits b = {15, 1, 20, 3, {2}, 2};
    return b.get() + b.n + b.m + b.typed() + b.o == 42 ? 42 : 1;
}

[[cccc::comptime]] Node *size_at_compile_time(void) {
    return MakeIntLiteral(TypeSize(GetType("Vec2")));
}

[[cccc::test(return = 42)]] int test_comptime_sees_the_layout(void) {
    return size_at_compile_time() == sizeof(Vec2) ? 42 : 1;
}
