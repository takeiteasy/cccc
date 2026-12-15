// CCCC_FLAGS: --build --build-dry-run
// CCCC_EXPECT_STDOUT: build succeeded \(1 target, 0 errors\)
//
// A single @build("default") factory, whatever its name, is what a build
// that names no target runs.

@build("default")
BuildTarget *configure(Builder *ctx) {
    BuildTarget *t = Executable(ctx, "singletest");
    AddSource(t, "examples/build_demo/src/main.c");
    return t;
}
