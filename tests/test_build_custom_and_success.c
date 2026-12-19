// CCCC_FLAGS: build
// CCCC_EXPECT_STDOUT: YES
//
// `true && echo YES` must parse and run the right-hand side once the
// left-hand side succeeds. Companion to test_build_custom_and_short_circuit.c.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *step = RunCustom(ctx, "andtest", "true && echo YES");
    return BuildDefault(ctx);
}
