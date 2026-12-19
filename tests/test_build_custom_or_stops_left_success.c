// CCCC_FLAGS: build
// CCCC_EXPECT_STDOUT: build succeeded
//
// `||`'s left side succeeding must short-circuit the right side. Using
// `false` on the right (rather than checking output text, which would
// spuriously match the verbatim command banner CCCC always prints) proves
// the point via exit code: if the right side ran unconditionally, the build
// would report failure instead of success here.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *step = RunCustom(ctx, "ortest", "true || false");
    return BuildDefault(ctx);
}
