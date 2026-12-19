// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_comptime_fault_at_line\.c:12:
// CCCC_EXPECT_STDERR: error: compile-time macro 'probe' aborted
// CCCC_EXPECT_STDERR: in expansion of macro 'probe' at .*test_comptime_fault_at_line\.c:17
// A fault in comptime code is reported at the line that faulted.
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *probe(void) {
    int *p = 0;
    int  x = 1;
    (void)x;
    *p = x;
    return MakeIntLiteral(42);
}

int main(void) {
    return probe();
}
