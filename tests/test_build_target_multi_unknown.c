// CCCC_FLAGS: --build --build-target=real --build-target=nope
// CCCC_EXPECT_STDERR: --build-target 'nope' does not match any declared target
//
// One unknown name among several fails the run before anything is built.

[[cccc::build]]
int build_main(Builder *ctx) {
    BuildTarget *t = Executable(ctx, "real");
    AddSource(t, "examples/build_demo/src/main.c");
    return Build(ctx, t);
}
