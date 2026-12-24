// CCCC_NATIVE_SKIP: --testing --native takes no setup hooks
// CCCC_FLAGS: --testing
// CCCC_EXPECT_STDERR: ^not ok 1 - covered
// CCCC_EXPECT_STDERR: ^not ok 2 - covered_too
// CCCC_EXPECT_STDERR: ^ok 3 - other_flags
// CCCC_EXPECT_STDERR: ^not ok 4 - set_up_again
// CCCC_EXPECT_STDERR: ^ok 5 - outside
// CCCC_REJECT_STDERR: must not run
// A once setup that fails fails the tests it covers, which do not run.
#include <cccc/testing.h>
#include <stdio.h>
#include <stdlib.h>

[[cccc::test_setup(suite = "bad", once)]]
void bad_up(void) { AssertEq(1, 2); }

[[cccc::test(suite = "bad")]]
void covered(void) { puts("must not run"); }
[[cccc::test(suite = "bad")]]
void covered_too(void) { puts("must not run"); }

// Fails only when run again after a change of flags. The environment outlives
// the recompile; globals do not.
[[cccc::test_setup(suite = "again", once)]]
void again_up(void) {
    AssertEq(getenv("ONCE_SETUP_RAN") == NULL, 1);
    setenv("ONCE_SETUP_RAN", "1", 1);
}
[[cccc::test(suite = "again", flags = "-3")]]
void other_flags(void) {}
[[cccc::test(suite = "again")]]
void set_up_again(void) { puts("must not run"); }

[[cccc::test]]
void outside(void) {}
