// CCCC_NATIVE_SKIP: --testing --native takes no setup hooks
// CCCC_FLAGS: --testing --test=x
// A `once` teardown runs only when a test it covers ran, an exit_code one too.
// CCCC_EXPECT_STDOUT: ^ok 1 - x.# s down.# x down
// CCCC_REJECT_STDOUT: other down
#include <cccc/testing.h>
#include <stdio.h>
#include <stdlib.h>

[[cccc::test_teardown(suite = "s", once)]]
void s_down(void) { puts("# s down"); }
[[cccc::test_teardown(name = "x", once)]]
void x_down(void) { puts("# x down"); }
[[cccc::test_teardown(suite = "other", once)]]
void other_down(void) { puts("# other down"); }
[[cccc::test_teardown(name = "y", once)]]
void y_down(void) { puts("# other down"); }

[[cccc::test(suite = "s", exit_code = 3)]]
void x(void) { exit(3); }
[[cccc::test(suite = "other")]]
void y(void) {}
