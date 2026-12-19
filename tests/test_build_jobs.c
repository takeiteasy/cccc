// CCCC_FLAGS: build --out-dir=build/test_jobs_out --jobs=4
// CCCC_EXPECT_STDOUT: build succeeded \(1 target, 0 errors\)
//
// Verify -j=N: compiles multiple sources in parallel and still
// produces a working executable.  Uses all three sources from the build_demo
// to keep the test self-contained without adding fixtures.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    const char  *inc = "examples/build_demo/include";

    BuildTarget *app = Executable(ctx, "jobs_app");
    AddSource(app, "examples/build_demo/src/lib/sum.c");
    AddSource(app, "examples/build_demo/src/greet.c");
    AddSource(app, "examples/build_demo/src/main.c");
    AddInclude(app, inc);

    return BuildDefault(ctx);
}
