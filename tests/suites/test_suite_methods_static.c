// CCCC_FLAGS: --testing
// Methods without a receiver, and calls through the type: T.f().

#include <cccc/methods.h>
#include <cccc/testing.h>

typedef struct Vec2 {
    int x, y;
    int len(const Vec2 *self) { return self->x + self->y; }
    void scale(Vec2 *self, int k) { self->x *= k, self->y *= k; }
    static Vec2 make(int x, int y) { return (Vec2){x, y}; }
    static inline int three(void) { return 3; }
    static int elsewhere(void);
} Vec2;
int Vec2_elsewhere(void) { return Vec2.three() + 1; }

@static_method(Vec2, zero) Vec2 vec2_zero(void) { return (Vec2){0}; }
@static_method(Vec2) int own_name(int k) { return k; }
struct S {
    int a;
    static int n(void) { return 5; }
};
union U {
    int a;
    static int n(void) { return 6; }
};
typedef struct {
    int size;
} Wins;
@method(size) int wins_size(Wins *w) { return w->size * 2; }

int file_scope[sizeof(Vec2.three())];

[[cccc::test(return = 42)]] int test_static_calls(void) {
    Vec2 v = Vec2.make(3, 4);
    if (v.x != 3 || Vec2.zero().y != 0 || Vec2.own_name(9) != 9)
        return 1;
    return Vec2.elsewhere() == 4 && Vec2.make(1, 2).len() == 3 ? 42 : 2;
}

[[cccc::test(return = 42)]] int test_receiver_as_written(void) {
    Vec2 v = {3, 4};
    Vec2.scale(&v, 2);
    Wins w = {5};
    return Vec2.len(&v) == 14 && w.size == 5 && Wins.size(&w) == 10 ? 42 : 1;
}

[[cccc::test(return = 42)]] int test_tags(void) {
    struct S.n();
    union U.n();
    return struct S.n() == 5 && union U.n() == 6 ? 42 : 1;
}

[[cccc::test(return = 42)]] int test_every_expression_position(void) {
    typeof(Vec2.zero()) z = Vec2.make(7, 7);
    auto w                = Vec2.make(1, 2);
    int  a[]              = {Vec2.three(), struct S.n()};
    if (z.x != 7 || w.y != 2 || a[1] != 5 || (Vec2.three()) != 3)
        return 1;
    if (sizeof(file_scope) != 4 * sizeof(int) || (long)Vec2.three() != 3)
        return 2;
    for (Vec2.three(); Vec2.three() != 3;)
        return 3;
    while (Vec2.three() == 4)
        return 4;
    return Vec2.three() == 3 ? Vec2.own_name(42) : 5;
}

[[cccc::test(return = 42)]] int test_variable_hides_the_type(void) {
    struct {
        int x;
    } Vec2 = {42};
    return Vec2.x;
}
