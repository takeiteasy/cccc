// CCCC_FLAGS: --build --build-dry-run --build-triple=aarch64-linux-gnu
// CCCC_EXPECT_STDOUT: --target=aarch64-linux-gnu
//
// --build-triple applies the triple to all targets (multi-target case).
// Verified via dry-run so no cross-compiler is needed.

int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *a = Executable(ctx, "app");
    AddSource(a, "src/cccc/main.c");
    BuildTarget *b = StaticLib(ctx, "mylib");
    AddSource(b, "src/cccc/main.c");
    return BuildDefault(ctx);
}
