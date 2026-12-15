// CCCC_FLAGS: --build --build-target=nope
// CCCC_EXPECT_STDERR: does not match any declared target
//
// --build-target=NAME with a name that does not exist must print an error
// that names the unknown target and lists available targets.

int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *t = Executable(ctx, "real");
    AddSource(t, "examples/build_demo/src/main.c");
    return Build(ctx, t);
}
