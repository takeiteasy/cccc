// CCCC_FLAGS: --testing
// A local whose address only an expansion takes keeps its frame.

#include <cccc/reflection.h>
#include <cccc/testing.h>

typedef struct V {
    int x, y;
} V;

static int sum(V *v) {
    int pad[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    return v->x + v->y + pad[0] - 1;
}
[[cccc::comptime]] Node *address(Node *v) { return Quote("&$1", v); }
[[cccc::comptime]] Node *sum_of(Node *v) { return Quote("sum(&$1)", v); }

[[cccc::test(return = 42)]] int test_returned_call(void) {
    V  v = {40, 2};
    V *p = address(v);
    return sum(p);
}

static int written(void) {
    V   v = {40, 2};
    int n = sum(&v);
    return n;
}
static int quoted(void) {
    V   v = {40, 2};
    int n = sum_of(v);
    return n;
}
// The second local is at the address of the first, which has ended.
[[cccc::test(return = 42)]] int test_reused_address(void) {
    return written() == 42 ? quoted() : 1;
}

int by_pass(void) { return 1; }
[[cccc::comptime]] void set_body(void) {
    FnSetBody(FindGlobal("by_pass"),
              Quote("{ V v = {40, 2}; V *p = &v; return sum(p); }"));
}
[[cccc::comptime]] void install(void) {
    RegisterPass(PASS_UNIT, __cccc_reflect(set_body));
}
install();

[[cccc::test(return = 42)]] int test_body_from_a_pass(void) {
    return by_pass();
}
