// CCCC_FLAGS: build --dry-run --triple=aarch64-linux-gnu
// CCCC_EXPECT_STDOUT: --target=aarch64-linux-gnu
//
// --triple=TRIPLE appends --target=<triple> to compile and link
// invocations.  Verified via dry-run so no cross-compiler is needed.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *t = Executable(ctx, "app");
    AddSource(t, "src/cccc/main.c");
    return BuildDefault(ctx);
}
