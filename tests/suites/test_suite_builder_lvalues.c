// CCCC_FLAGS: --testing
// What MakeUnary(NK_ADDR, ...) and MakeAssign take. What they refuse is in
// tests/smoke/builder_null_args.sh.

#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>

typedef struct V {
    int a, b;
} V;

typedef struct Outer {
    int bits : 7;
    V   in;
} Outer;

static V     g_v    = {40, 2};
static Outer g_o    = {1, {40, 2}};
static int   g_a[3] = {1, 42, 3};

static int sum(const V *v) {
    return v->a + v->b;
}

static int de(const int *p) {
    return *p;
}

static int call(int (*f)(const int *)) {
    return f(&g_a[1]);
}

[[cccc::comptime]]
Node *the_v(void) {
    return MakeVarRef("g_v");
}

[[cccc::comptime]]
Node *the_bits(void) {
    return Quote("g_o.bits");
}

[[cccc::comptime]]
Node *pass(const char *fn, Node *object) {
    Node *args[1] = {MakeUnary(NK_ADDR, object)};
    return MakeFuncCall(MakeVarRef(fn), args, 1);
}

[[cccc::comptime]]
Node *of_member(void) {
    return pass("sum", MakeMember(MakeVarRef("g_o"), "in"));
}

[[cccc::comptime]]
Node *of_element(void) {
    return pass("de", MakeSubscript(MakeVarRef("g_a"), MakeIntLiteral(1)));
}

[[cccc::comptime]]
Node *of_literal(void) {
    return pass("sum", CompoundLiteral(GetType("V"), MakeIntLiteral(40),
                                       MakeIntLiteral(2)));
}

[[cccc::comptime]]
Node *of_array_literal(void) {
    Node *a = InitArray(GetType("int"), MakeIntLiteral(1), MakeIntLiteral(42));
    return pass("de", MakeSubscript(a, MakeIntLiteral(1)));
}

[[cccc::comptime]]
Node *of_function(void) {
    return pass("call", MakeVarRef("de"));
}

[[cccc::comptime]]
Node *of_comma(void) {
    return pass("sum", Quote("(1, g_v)"));
}

[[cccc::comptime]]
Node *of_macro(void) {
    return pass("sum", Quote("the_v()"));
}

[[cccc::comptime]]
Node *of_macro_in_comma(void) {
    return pass("sum", Quote("(1, the_v())"));
}

[[cccc::comptime]]
Node *of_macro_member(void) {
    return pass("de", Quote("the_v().a"));
}

[[cccc::comptime]]
Node *set(Node *target, Node *value) {
    return MakeAssign(target, value);
}

#pragma cccc suite begin "builder_lvalues"

[[cccc::test]]
void test_address(void) {
    AssertEq(of_member(), 42);
    AssertEq(of_element(), 42);
    AssertEq(of_function(), 42);
    AssertEq(of_comma(), 42);
}

[[cccc::test]]
void test_address_of_literals(void) {
    AssertEq(of_literal(), 42);
    AssertEq(of_array_literal(), 42);
}

[[cccc::test]]
void test_address_of_macro_calls(void) {
    AssertEq(of_macro(), 42);
    AssertEq(of_macro_in_comma(), 42);
    AssertEq(of_macro_member(), 40);
}

[[cccc::test]]
void test_assignment(void) {
    int n = 0;
    set(n, 42);
    AssertEq(n, 42);
    set(g_o.bits, 7);
    AssertEq(g_o.bits, 7);
    set(the_bits(), 9);
    AssertEq(g_o.bits, 9);
    set((g_a)[2], 5);
    AssertEq(g_a[2], 5);
}

#pragma cccc suite end
