// CCCC_FLAGS: --testing
// Free functions as methods: @method.

#include <cccc/methods.h>
#include <cccc/testing.h>
#include <stdarg.h>

typedef struct Vec2 {
    int x, y;
} Vec2;
typedef struct {
    int x, y, z;
} Vec3;
typedef struct {
    int (*len)(int);
} Handler;
union Pun {
    int   i;
    float f;
};
typedef struct Node Node;

@method int count(const Node *n);
@method(len) int vec2_len(const Vec2 *self) { return self->x + self->y; }
@method(len) int vec3_len(const Vec3 *v) { return v->x + v->y + v->z; }
@method int dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
@method Vec2 *scale(Vec2 *self, long k) {
    self->x *= k;
    self->y *= k;
    return self;
}
@method(len) int handler_len(Handler *self) { return self->len(1) * 1000; }
@method int geti(union Pun *u) { return u->i; }
@method static inline int hidden(Vec2 *self) { return self->x + 1; }
@method int sum(Vec2 *self, int n, ...) {
    va_list ap;
    int     total = self->x;
    va_start(ap, n);
    while (n--)
        total += va_arg(ap, int);
    va_end(ap);
    return total;
}

struct Node {
    int   v;
    Node *next;
};
int count(const Node *n) { return n->next ? 1 + n->next->count() : 1; }
@method int is_odd(Node *n, int k);
@method int is_even(Node *n, int k) { return k == 0 || n->is_odd(k - 1); }
@method int is_odd(Node *n, int k) { return k != 0 && n->is_even(k - 1); }

static int  calls;
static Vec2 make(int x, int y) {
    calls++;
    return (Vec2){x, y};
}
static int twice(int a) { return a * 2; }

[[cccc::test(return = 42)]] int test_value_and_pointer(void) {
    Vec2 v = {1, 2}, *p = &v;
    return v.len() == 3 && p->len() == 3 && (&v)->len() == 3 ? 42 : 1;
}

[[cccc::test(return = 42)]] int test_one_name_per_type(void) {
    Vec2       v = {1, 2};
    const Vec3 w = {4, 5, 6};
    return v.len() == 3 && w.len() == 15 ? 42 : 1;
}

[[cccc::test(return = 42)]] int test_receiver_by_value(void) {
    Vec2 v = {1, 2}, *p = &v;
    return v.dot((Vec2){3, 4}) == 11 && p->dot(v) == 5 ? 42 : 1;
}

[[cccc::test(return = 42)]] int test_method_changes_the_receiver(void) {
    Vec2 v = {1, 2};
    v.scale(3)->scale(2);
    return v.x == 6 && v.y == 12 ? 42 : 1;
}

[[cccc::test(return = 42)]] int test_temporary_receiver(void) {
    calls = 0;
    if (make(5, 6).len() != 11 || make(1, 1).scale(9)->len() != 18)
        return 1;
    if ((Vec2){2, 3}.len() != 5 || make(1, 2).dot(make(3, 4)) != 11)
        return 2;
    return calls == 4 ? 42 : 3;
}

[[cccc::test(return = 42)]] int test_receiver_is_evaluated_once(void) {
    Vec2 a[3] = {{1, 1}, {2, 2}, {3, 3}}, *p = a;
    int  i    = 0;
    if (a[++i].len() != 4 || i != 1)
        return 1;
    return (++p)->scale(2)->len() == 8 && p == a + 1 ? 42 : 2;
}

[[cccc::test(return = 42)]] int test_member_wins(void) {
    Handler h = {twice};
    return h.len(4) == 8 && handler_len(&h) == 2000 ? 42 : 1;
}

[[cccc::test(return = 42)]] int test_recursion_and_forward_calls(void) {
    Node a = {1}, b = {2, &a}, c = {3, &b};
    return c.count() == 3 && c.is_even(4) && !c.is_odd(4) ? 42 : 1;
}

[[cccc::test(return = 42)]] int test_union_static_and_variadic(void) {
    union Pun u = {7};
    Vec2      v = {1, 2};
    return u.geti() == 7 && v.hidden() == 2 && v.sum(3, 4, 5, 6) == 16 ? 42 : 1;
}

[[cccc::test(return = 42)]] int test_type_of_a_call(void) {
    Vec2 v       = {1, 2};
    auto n       = v.len();
    int  a[sizeof(v.scale(2))];
    typeof(v.dot(v)) d = v.dot(v);
    return n == 3 && sizeof(a) == sizeof(Vec2 *) * sizeof(int) && d == 5 &&
                   v.x == 1
               ? 42
               : 1;
}

[[cccc::comptime]] Node *quoted(Node *v) { return Quote("$1.len()", v); }

[[cccc::test(return = 42)]] int test_quoted_call(void) {
    Vec2 v = {40, 2};
    return quoted(v);
}
