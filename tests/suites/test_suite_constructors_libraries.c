// T(...) with methods, the safety libraries, comptime code and blocks.
#include <cccc/constructors.h>
#include <cccc/methods.h>
#include <cccc/safec.h>
#include <cccc/testing.h>
#include <stdlib.h>
#pragma cccc suite begin "constructors_libraries"

typedef struct Vec2 {
    int x, y = 2;
    int sum(const Vec2 *self) {
        return self->x + self->y;
    }
    static Vec2 square(int side) {
        return Vec2(side, side);
    }
} Vec2;

typedef struct Turn {
    int angle;
    static @ctor Turn from_steps(int steps) {
        return (Turn){steps * 90};
    }
} Turn;

[[cccc::test]]
void methods(void) {
    Vec2(1, 2).sum();
    AssertEq(Vec2(40).sum(), 42);
    AssertEq((Vec2(40)).sum(), 42);
    AssertEq(Vec2.square(21).sum(), 42);
    AssertEq(Turn(2).angle, 180);
    AssertEq(Turn.from_steps(1).angle, 90);
}

typedef struct {
    int *@owned value;
    int  uses = 1;
} Owner;

typedef struct {
    int               count;
    int *@array @count(count) items;
} Slice;

[[cccc::test]]
void marked_members(void) {
    int *@owned p = malloc(sizeof(int));
    if (!p)
        return;
    *p         = 41;
    Owner owner = Owner(p);
    AssertEq(*owner.value + owner.uses, 42);
    free(owner.value);
    int   items[3] = {1, 2, 42};
    Slice s        = Slice(3, items);
    AssertEq(s.items[2], 42);
}

[[cccc::comptime]] Node *make(Node *x) {
    return Quote("Vec2($1, 5)", x);
}
[[cccc::comptime]] Node *two(void) {
    return Quote("2");
}
// The comptime copy of the type has the member's default too.
[[cccc::comptime]] Node *sum_at_comptime(void) {
    Vec2 v = {40, 2};
    return MakeIntLiteral(v.x + v.y);
}

Vec2 global = Vec2(40, two());

[[cccc::test]]
void comptime_code(void) {
    AssertEq(make(3).y, 5);
    AssertEq(global.sum(), 42);
    AssertEq(Vec2(two(), two()).sum(), 4);
    AssertEq(sum_at_comptime(), 42);
}

[[cccc::test]]
void blocks(void) {
    int  n             = 40;
    Vec2 (^make_it)(int) = ^Vec2(int y) {
        return Vec2(n, y);
    };
    AssertEq(make_it(2).sum(), 42);
}

constexpr Vec2 constant = Vec2(40, 2);
static_assert(constant.x + constant.y == 42);

[[cccc::test]]
void constexpr_objects(void) {
    constexpr Vec2 local = Vec2(1);
    static_assert(local.y == 2);
    AssertEq(local.x, 1);
}

#pragma cccc suite end
