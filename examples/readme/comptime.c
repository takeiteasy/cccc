#include <cccc/building.h>
#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
#include <stdio.h>

typedef struct { int x, y; } Vec2;

// A call-site macro: the call is replaced by the returned template.
[[cccc::comptime]] Node *square(Node *x) {
    return Quote("($1) * ($1)", x);
}

// A comptime function in a global initializer folds to a constant.
[[cccc::comptime]] Node *pow2(Node *k) {
    return Quote("1 << ($1)", k);
}

// A file-scope macro that emits a function over the struct.
[[cccc::comptime]] Node *emit_vec2_dot(void) {
    return Quote("{ int vec2_dot(Vec2 a, Vec2 b) {"
                 "      return a.x * b.x + a.y * b.y; } }");
}
emit_vec2_dot();

int TABLE_SIZE = pow2(8);                  // 256, computed at compile time

int main(void) {
    Vec2 a = { 3, 4 };
    Vec2 b = { square(2), 5 };                  // square(2) -> (2) * (2)
    printf("%d %d\n", TABLE_SIZE, vec2_dot(a, b));   // 256 32
    return 0;
}

// Discovered and run by `cccc --testing comptime.c`.
[[cccc::test]] void dot_product(void) {
    Vec2 a = { 3, 4 }, b = { square(2), 5 };
    AssertEq(vec2_dot(a, b), 32);
}

// Run by `cccc build comptime.c`.
@build("default") BuildTarget *demo(Builder *ctx) {
    BuildTarget *t = CcccExecutable(ctx, "demo");
    AddSource(t, "comptime.c");
    return t;
}
