// CCCC_FLAGS: --build --build-dry-run --build-cc=cc
// CCCC_EXPECT_STDOUT: cc
//
// --build-cc=COMPILER overrides the compiler binary for all targets.
// "cc" is available on any CI host.  Verified via dry-run.

int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *t = Executable(ctx, "app");
    AddSource(t, "src/cccc/main.c");
    return BuildDefault(ctx);
}
