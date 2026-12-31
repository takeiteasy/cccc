// CCCC_FLAGS: --testing

// Suite: an enum with _Bool underneath converts as _Bool does.

#include <cccc/testing.h>
#pragma cccc suite begin "bool_enum"

typedef enum : _Bool { OFF, ON } Switch;
typedef bool Flag;
enum named : Flag { NO, YES };
struct holder {
    Switch whole;
    Switch bit : 1;
};
static struct holder global = {(Switch)4, (Switch)256};
_Static_assert((Switch)256 == ON && sizeof(Switch) == 1);

static int as_argument(Switch s) { return s; }
static Switch as_result(int n) { return n; }

[[cccc::test]] void test_conversions(void) {
    int    n = 512;
    double d = 0.5;
    Switch s = OFF;
    AssertEq((int)(Switch)n, 1);
    AssertEq((int)(Switch)d, 1);
    AssertEq((int)(Switch)&n, 1);
    s = 256;
    AssertEq(s, 1);
    AssertEq(as_argument((Switch)n), 1);
    AssertEq(as_result(n), 1);
}
[[cccc::test]] void test_members(void) {
    AssertEq(global.whole, 1);
    AssertEq(global.bit, 1);
    struct holder local = {.whole = (Switch)8, .bit = (Switch)8};
    AssertEq(local.whole + local.bit, 2);
    local.bit = (Switch)0;
    AssertEq(local.whole + local.bit, 1);
}
[[cccc::test]] void test_arithmetic(void) {
    Switch s = ON;
    AssertEq(s + s, 2);
    AssertEq((int)sizeof(s + s), 4);
    s++;
    s++;
    AssertEq(s, 1);
    s |= 6;
    AssertEq(s, 1);
    s--;
    AssertEq(s, 0);
}
[[cccc::test]] void test_compatible(void) {
    AssertEq(_Generic((Switch)1, bool: 1, default: 0), 1);
    enum named n = YES;
    switch (n) {
        case NO: AssertTrue(0);
        case YES: break;
    }
}

#pragma cccc suite end
