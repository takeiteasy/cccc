// CCCC_FLAGS: build --dry-run --profile=debug
// CCCC_EXPECT_STDOUT: -g
// CCCC_EXPECT_STDOUT: -O0
//
// --profile=debug prepends -g and -O0 to each target's compile commands.
// Verified via dry-run so no real compilation is needed.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *t = Executable(ctx, "app");
    AddSource(t, "src/cccc/main.c");
    return BuildDefault(ctx);
}
