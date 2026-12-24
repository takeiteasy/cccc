// @unsafe lifts the rules of checked regions; the run-time checks it
// leaves are in tests/test_checked_unsafe_trap.c.
#include <cccc/checked.h>
#include <cccc/testing.h>

static int *raw(int *p) { return p; }

@checked static int block(int *p @array @count(n), int n) {
    @unsafe {
        int *any = raw((int *)p);
        int  plain[2] = {any[0], n};
        return plain[0] + plain[1];
    }
}
#pragma cccc checked begin
@unsafe static int *function(int *p) {
    int *q = p;
    return q;
}
#pragma cccc checked end
static int data[3] = {39, 1, 2};

[[cccc::test]] void test_block(void) { AssertEq(block(data, 3), 42); }
[[cccc::test]] void test_function(void) { AssertEq(function(data)[1], 1); }
