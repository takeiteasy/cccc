// CCCC_FLAGS: --build --build-dry-run --build-profile=release
// CCCC_EXPECT_STDOUT: -O2
// CCCC_EXPECT_STDOUT: -DNDEBUG
//
// --build-profile=release prepends -O2 and -DNDEBUG.

int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *t = Executable(ctx, "app");
    AddSource(t, "src/cccc/main.c");
    return BuildDefault(ctx);
}
