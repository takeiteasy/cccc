// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: terminated by host signal [0-9]+ in 'abort'
// CCCC_EXPECT_STDERR: test_comptime_host_abort\.c:12: error: compile-time execution terminated
// CCCC_REJECT_STDERR: error(s)? generated
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
#include <stdlib.h>
#pragma cccc comptime end

[[cccc::comptime]]
Node *probe(void) {
    abort();
    return __builtin_ast_int_literal(42);
}

int main(void) {
    return probe();
}
