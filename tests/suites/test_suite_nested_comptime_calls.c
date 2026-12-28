// Comptime calls written inside a template, and as constexpr values.
#include <cccc/reflection.h>
#include <cccc/testing.h>

[[cccc::comptime]]
Node *sum(Node *a, Node *b) { return Quote("$1 + $2", a, b); }

[[cccc::comptime]]
Node *sign(Node *a, Node *b) { return Quote("($1 > $2) - ($1 < $2)", a, b); }

[[cccc::comptime]]
Node *first_arg(Node *a) { return Quote("sum($1, 3)", a); }

[[cccc::comptime]]
Node *same_twice(Node *a) { return Quote("sum($1, $1)", a); }

[[cccc::comptime]]
Node *several(Node *a) { return Quote("$1 + sum($1, 1) + sum(2, $1)", a); }

[[cccc::comptime]]
Node *nested(Node *a) { return Quote("sum(sum($1, 1), sign($1, 0))", a); }

[[cccc::test]]
void placeholder_arguments(void) {
    int x = 39;
    AssertEq(first_arg(x), 42);
    AssertEq(same_twice(x), 78);
    AssertEq(several(x), 120);
    AssertEq(nested(x), 41);
    AssertEq(nested(39), 41);
}

[[cccc::comptime]]
Node *two(void) { return Quote("2"); }

typedef struct {
    int    a, b[2];
    double d;
} S;

constexpr int        two_global = two();
static constexpr S   filled     = {two(), {1, two() + 1}, two()};
static int           sized[two_global + 1];

[[cccc::test]]
void constexpr_values(void) {
    constexpr int    local = two() + 1;
    constexpr double real  = two();
    static_assert(two_global == 2);
    static_assert(local == 3);
    AssertEq(sizeof(sized), 3 * sizeof(int));
    Assert(real == 2.0);
    AssertEq(filled.a + filled.b[0] + filled.b[1], 6);
    Assert(filled.d == 2.0);
}
