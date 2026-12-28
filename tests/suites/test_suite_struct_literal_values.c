// A struct literal as the whole value of a constexpr object, and with comptime
// calls in a global's initializer.
#include <cccc/reflection.h>
#include <cccc/testing.h>

typedef struct {
    int x, y;
} Vec2;

typedef struct {
    Vec2        from, to;
    const char *name;
} Line;

constexpr Vec2 constant = (Vec2){40, 2};
constexpr Line nested   = {(Vec2){1, 2}, .to = (Vec2){.y = 4}};
static_assert(constant.x + constant.y == 42);
static_assert(nested.to.y == 4);

[[cccc::comptime]] Node *two(void) {
    return Quote("2");
}

Vec2 global      = (Vec2){40, two()};
Line global_line = {(Vec2){two(), 1}, (Vec2){3, two()}, "line"};
Line whole_line  = (Line){.to = (Vec2){two(), two()}, .name = "whole"};

[[cccc::test(suite = "struct_literal_values")]]
void constexpr_objects(void) {
    int            n     = 3;
    constexpr Vec2 local = (Vec2){5, 6};
    constexpr int  size  = sizeof((Vec2){n, n});
    static_assert(local.y == 6);
    AssertEq(local.x + size, 13);
}

[[cccc::test(suite = "struct_literal_values")]]
void comptime_calls_in_globals(void) {
    AssertEq(global.x + global.y, 42);
    AssertEq(global_line.from.x, 2);
    AssertEq(global_line.to.y, 2);
    AssertStrEq(global_line.name, "line");
    AssertEq(whole_line.to.x, 2);
    AssertStrEq(whole_line.name, "whole");
}
