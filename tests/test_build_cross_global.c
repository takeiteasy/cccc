// CCCC_FLAGS: build --dry-run --triple=aarch64-linux-gnu
// CCCC_EXPECT_STDOUT: --target=aarch64-linux-gnu
//
// --triple applies the triple to all targets (multi-target case).
// Verified via dry-run so no cross-compiler is needed.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *a = Executable(ctx, "app");
    AddSource(a, "src/cccc/main.c");
    BuildTarget *b = StaticLib(ctx, "mylib");
    AddSource(b, "src/cccc/main.c");
    return BuildDefault(ctx);
}
