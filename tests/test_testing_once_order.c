// CCCC_NATIVE_SKIP: --testing --native takes no setup hooks
// CCCC_FLAGS: --testing
// When each kind of `once` hook runs: for the whole run, a suite, a suite tree,
// and a name pattern. "a" and "alone" have teardowns with no setup.
// CCCC_EXPECT_STDOUT: 1\.\.9.# Suite: a.# run up.# a1.ok 1 - a1.# Suite: a/b.# b up.# b1.ok 2 - b1.# b down.# Suite: a.# a2.ok 3 - a2.# a tree down.# a down.# Suite: alone.# alone1.ok 4 - alone1.# alone down.# alone down 2.# Suite: both.# both up.# pick1.ok 5 - pick1.# z1.ok 6 - z1.# both down.# Suite: broken.# broken up.not ok 7 - never
// CCCC_EXPECT_STDOUT: not ok 7 - never.  ---.  message: [^#]*  \.\.\..# Suite: flags.# f1.ok 8 - f1.# flags down.# pick down.# run down.# run up.# f2.ok 9 - f2.# flags down.# run down.$
// CCCC_EXPECT_STDERR: ^not ok 7 - never
#include <cccc/testing.h>
#include <stdio.h>

[[cccc::test_teardown(once)]]
void run_down(void) { puts("# run down"); }
[[cccc::test_setup(suite = "a/b", once)]]
void b_up(void) { puts("# b up"); }
[[cccc::test_setup(once)]]
void run_up(void) { puts("# run up"); }
[[cccc::test_teardown(suite = "a", once, inherit)]]
void a_tree_down(void) { puts("# a tree down"); }
[[cccc::test_teardown(suite = "a", once)]]
void a_down(void) { puts("# a down"); }
[[cccc::test_teardown(suite = "a/b", once)]]
void b_down(void) { puts("# b down"); }
[[cccc::test_teardown(suite = "alone", once)]]
void alone_down(void) { puts("# alone down"); }
[[cccc::test_teardown(suite = "alone", once)]]
void alone_down_2(void) { puts("# alone down 2"); }
[[cccc::test_setup(suite = "both", name = "pick*", once)]]
void both_up(void) { puts("# both up"); }
[[cccc::test_teardown(suite = "both", name = "pick*", once)]]
void both_down(void) { puts("# both down"); }
[[cccc::test_teardown(name = "pick*", once)]]
void pick_down(void) { puts("# pick down"); }
[[cccc::test_teardown(name = "nothing*", once)]]
void nothing_down(void) { puts("# nothing down"); }
[[cccc::test_setup(suite = "broken", once)]]
void broken_up(void) {
    puts("# broken up");
    Assert(0);
}
[[cccc::test_teardown(suite = "broken", once)]]
void broken_down(void) { puts("# broken down"); }
[[cccc::test_teardown(suite = "flags", once)]]
void flags_down(void) { puts("# flags down"); }

[[cccc::test(suite = "a")]]
void a1(void) { puts("# a1"); }
[[cccc::test(suite = "a/b")]]
void b1(void) { puts("# b1"); }
[[cccc::test(suite = "a")]]
void a2(void) { puts("# a2"); }
[[cccc::test(suite = "alone")]]
void alone1(void) { puts("# alone1"); }
[[cccc::test(suite = "both")]]
void pick1(void) { puts("# pick1"); }
[[cccc::test(suite = "both")]]
void z1(void) { puts("# z1"); }
[[cccc::test(suite = "broken")]]
void never(void) { puts("# never"); }
[[cccc::test(suite = "flags")]]
void f1(void) { puts("# f1"); }
[[cccc::test(suite = "flags", flags = "-3")]]
void f2(void) { puts("# f2"); }
