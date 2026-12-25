#include <cccc/reflection.h>
#include <cccc/testing.h>

// Reaching the end of a function gives a zero value.

enum E { A, B };
typedef struct { int a[40]; } Big;
static Big big = {{42}};

static Big aggregate(int c) { if (c) return big; }
static int all_named(enum E e) { switch (e) { case A: return 1; case B: return 2; } }

static int loops_back(int c) { goto in; for (;;) { if (c) break; in: c++; } }

[[cccc::comptime]]
Node *give(Node *value) { return Quote("return $1;", value); }

static int scalar_by_macro(void) { give(42); }
static Big aggregate_by_macro(void) { give(big); }
static Big maybe_by_macro(int c) { if (c) { give(big); } }

#pragma cccc suite begin "function_end"

[[cccc::test(return = 42)]]
int struct_result(void) {
    Big none = aggregate(0);
    for (int i = 0; i < 40; i++)
        Assert(none.a[i] == 0);
    return aggregate(1).a[0];
}

[[cccc::test(return = 0)]]
int enum_value_without_a_name(void) { return all_named((enum E)7); }

[[cccc::test(return = 0)]]
int left_after_looping_back(void) { return loops_back(3); }

[[cccc::test(return = 42)]]
int comptime_return(void) {
    Assert(scalar_by_macro() == 42 && maybe_by_macro(0).a[0] == 0);
    Assert(maybe_by_macro(1).a[0] == 42);
    return aggregate_by_macro().a[0];
}

#pragma cccc suite end
