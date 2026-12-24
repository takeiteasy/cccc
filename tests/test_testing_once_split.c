// CCCC_NATIVE_SKIP: --testing --native takes no setup hooks
// CCCC_FLAGS: --testing
// `once` hooks run around each group of a suite whose tests are not next to
// each other.
// CCCC_EXPECT_STDOUT: # Suite: s.# s up.# s1 1 0.ok 1 - s1.# s down 1.# Suite: other.# other 0 0.ok 2 - other.# Suite: s.# s up.# s2 1 0.ok 3 - s2.# Suite: s/sub.# sub 1 0.ok 4 - sub.# Suite
// CCCC_EXPECT_STDOUT: # Suite: s.# s3 1 0.ok 5 - s3.# s down 1.# Suite: \(none\).# loose 0 0.ok 6 - loose.# Suite: s.# s up.# s4 1 0.ok 7 - s4.# s down 1.# Suite: tree/x.# tree up.# x up.# x1 2 2.ok 8 - x1.# x down.# Suite
// CCCC_EXPECT_STDOUT: # Suite: tree/y.# y1 2 0.ok 9 - y1.# Suite: tree/x.# x up.# x2 2 2.ok 10 - x2.# x down.# tree down.# Suite: \(none\).# loose2 0 0.ok 11 - loose2.# Suite
// CCCC_EXPECT_STDOUT: # Suite: tree/y.# tree up.# y2 2 0.ok 12 - y2.# tree down.# Suite: alone.# alone1 0 0.ok 13 - alone1.# alone down.# Suite: \(none\).# loose3 0 0.ok 14 - loose3.# Suite
// CCCC_EXPECT_STDOUT: # Suite: alone.# alone2 0 0.ok 15 - alone2.# alone down.# Suite: both.# pick up.# pick1 9 0.ok 16 - pick1.# pick down.# Suite: \(none\).# loose4 0 0.ok 17 - loose4.# Suite
// CCCC_EXPECT_STDOUT: # Suite: both.# plain 0 0.ok 18 - plain.# pick up.# pick2 9 0.ok 19 - pick2.# pick down.# Suite: f.# f up.# f1 5 0.ok 20 - f1.# f down.# f up.# f2 5 0.ok 21 - f2.# f down.# Suite
// CCCC_EXPECT_STDOUT: # Suite: \(none\).# loose5 0 0.ok 22 - loose5.# Suite: f.# f up.# f3 5 0.ok 23 - f3.# f down.# Suite: bad.# bad up 0.# b1 7 0.ok 24 - b1.# bad down.# Suite
// CCCC_EXPECT_STDOUT: # Suite: \(none\).# loose6 0 0.ok 25 - loose6.# Suite: bad.# bad up 1.not ok 26 - b2.  ---.  message: [^#]*.  \.\.\..# bad up 2.# b3 7 0.ok 27 - b3.# bad down.$
// CCCC_EXPECT_STDERR: ^not ok 26 - b2
#include <cccc/testing.h>
#include <stdio.h>
#include <stdlib.h>

static int up, inner;

#define UP(name, ...)                                                          \
    [[cccc::test_setup(__VA_ARGS__, once)]] void name(void)
#define DOWN(name, ...)                                                        \
    [[cccc::test_teardown(__VA_ARGS__, once)]] void name(void)
#define TEST(name, ...)                                                        \
    [[cccc::test(__VA_ARGS__)]] void name(void) {                              \
        printf("# " #name " %d %d\n", up, inner);                              \
    }

UP(s_up, suite = "s") { up += 1; puts("# s up"); }
DOWN(s_down, suite = "s") { printf("# s down %d\n", up); }
TEST(s1, suite = "s")
TEST(other, suite = "other")
TEST(s2, suite = "s")
TEST(sub, suite = "s/sub")
TEST(s3, suite = "s")
TEST(loose)
TEST(s4, suite = "s")

UP(tree_up, suite = "tree", inherit) { up += 2; puts("# tree up"); }
DOWN(tree_down, suite = "tree", inherit) { puts("# tree down"); }
UP(x_up, suite = "tree/x") { inner += up; puts("# x up"); }
DOWN(x_down, suite = "tree/x") { puts("# x down"); }
TEST(x1, suite = "tree/x")
TEST(y1, suite = "tree/y")
TEST(x2, suite = "tree/x")
TEST(loose2)
TEST(y2, suite = "tree/y")

DOWN(alone_down, suite = "alone") { puts("# alone down"); }
TEST(alone1, suite = "alone")
TEST(loose3)
TEST(alone2, suite = "alone")

UP(pick_up, suite = "both", name = "pick*") { up = 9; puts("# pick up"); }
DOWN(pick_down, suite = "both", name = "pick*") { puts("# pick down"); }
TEST(pick1, suite = "both")
TEST(loose4)
TEST(plain, suite = "both")
TEST(pick2, suite = "both")

UP(f_up, suite = "f") { up = 5; puts("# f up"); }
DOWN(f_down, suite = "f") { puts("# f down"); }
TEST(f1, suite = "f")
TEST(f2, suite = "f", flags = "-3")
TEST(loose5, flags = "-3")
TEST(f3, suite = "f")

// Fails when the suite is entered a second time.
UP(bad_up, suite = "bad") {
    const char *entered = getenv("ONCE_SPLIT_ENTERED");
    int         count   = entered ? atoi(entered) : 0;
    char        next[2] = {'1' + count, 0};
    setenv("ONCE_SPLIT_ENTERED", next, 1);
    printf("# bad up %d\n", count);
    Assert(count != 1);
    up = 7;
}
DOWN(bad_down, suite = "bad") { puts("# bad down"); }
TEST(b1, suite = "bad")
TEST(loose6)
TEST(b2, suite = "bad")
TEST(b3, suite = "bad")
