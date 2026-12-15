// CCCC_FLAGS: --build --build-target=app --build-target=other
// CCCC_EXPECT_STDERR: mixes factory names with other targets
//
// A factory name cannot be combined with a plain target name.

[[cccc::build]]
BuildTarget *app(Builder *ctx) {
    BuildTarget *t = Executable(ctx, "app");
    AddSource(t, "examples/build_demo/src/main.c");
    return t;
}

int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *t = Executable(ctx, "other");
    AddSource(t, "examples/build_demo/src/main.c");
    return Build(ctx, t);
}
