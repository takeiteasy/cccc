// CCCC_NATIVE_SKIP: --testing --native takes no setup hooks
// CCCC_FLAGS: --testing
// What a name pattern's `once` setup did outlives the suites it first ran in.
// CCCC_EXPECT_STDOUT: # first down 1.# deep down 1.ok 7 - first_other_flags.# first down 1.# deep down 1.$
// CCCC_EXPECT_STDERR: ^ok 1 - before
#include <cccc/testing.h>
#include <stdio.h>

static int early, first, deep, suite_only, sub_only;
static int wide = 1; // each hook sets one of its bytes
static struct {
    int hook, untouched;
} pair = {0, 5};
static int *pointer;

[[cccc::test_setup(name = "*before*", once)]]
void early_up(void) { early++; }
[[cccc::test_setup(name = "first*", once)]]
void first_up(void) {
    first++;
    wide += 0x100;
    pair.hook = 3;
    pointer   = &first;
}
[[cccc::test_teardown(name = "first*", once)]]
void first_down(void) { printf("# first down %d\n", first); }
[[cccc::test_setup(name = "deep*", once)]]
void deep_up(void) { deep++; }
[[cccc::test_teardown(name = "deep*", once)]]
void deep_down(void) { printf("# deep down %d\n", deep); }

[[cccc::test_setup(suite = "s", once)]]
void s_up(void) {
    suite_only++;
    wide += 0x10000;
}
[[cccc::test_setup(suite = "s/sub", once)]]
void sub_up(void) { sub_only++; }

[[cccc::test]]
void before(void) { AssertEq(early, 1); }

[[cccc::test(suite = "s")]]
void first_in_suite(void) {
    AssertEq(early, 1);
    AssertEq(first, 1);
    AssertEq(suite_only, 1);
    AssertEq(wide, 0x10101);
}
[[cccc::test(suite = "s/sub")]]
void deep_in_sub(void) {
    AssertEq(first, 1);
    AssertEq(deep, 1);
    AssertEq(sub_only, 1);
}
[[cccc::test(suite = "s")]]
void back_in_suite(void) {
    AssertEq(deep, 1);
    AssertEq(suite_only, 1);
    AssertEq(sub_only, 0);
}
[[cccc::test]]
void first_outside(void) {
    AssertEq(early, 1);
    AssertEq(first, 1);
    AssertEq(deep, 1);
    AssertEq(suite_only, 0);
    AssertEq(sub_only, 0);
    AssertEq(wide, 0x10101); // whole, not a mix of bytes
    AssertEq(pair.hook, 3);
    AssertEq(pair.untouched, 5);
    AssertEq(*pointer, 1);
}
[[cccc::test(suite = "s/sub")]]
void deep_again(void) {
    AssertEq(first, 1);
    AssertEq(deep, 1);
    AssertEq(suite_only, 0); // its hook does not inherit
    AssertEq(sub_only, 1);
}
[[cccc::test(suite = "other", flags = "-3")]]
void first_other_flags(void) {
    AssertEq(first, 1);
    AssertEq(deep, 1);
    AssertEq(suite_only, 0);
}
