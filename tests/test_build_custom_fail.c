// CCCC_FLAGS: build
// CCCC_EXPECT_STDERR: custom step 'mustfail' failed
//
// A RunCustom step that exits with a non-zero code must fail the build.
// Verified by checking that the expected diagnostic appears on stderr and that
// the build exits with a non-zero code (treated as a negative_pass by the
// test runner when CCCC_EXPECT_STDERR is set in cccc build mode).
//
// This test guards that the shell reports a command's real exit status; a
// discarded status would let a failing custom step report success.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *step = RunCustom(ctx, "mustfail", "false");
    return BuildDefault(ctx);
}
