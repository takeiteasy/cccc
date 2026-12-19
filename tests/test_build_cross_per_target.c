// CCCC_FLAGS: build --dry-run
// CCCC_EXPECT_STDOUT: --target=aarch64-linux-gnu
//
// SetTargetTriple() applies --target=<triple> to a single target.
// Verified via dry-run so no cross-compiler is needed.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *t = Executable(ctx, "cross_app");
    AddSource(t, "src/cccc/main.c");
    SetTargetTriple(t, "aarch64-linux-gnu");
    return BuildDefault(ctx);
}
