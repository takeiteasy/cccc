// CCCC_FLAGS: build --out-dir=build/test_quiet_out --quiet
// CCCC_EXPECT_STDOUT: build succeeded \(1 target, 0 errors\)
//
// --quiet suppresses per-step command lines but still prints the
// final summary.  We verify the summary is present; the test runner would
// fail if the build itself errored out.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *app = Executable(ctx, "quiet_app");
    AddSource(app, "examples/build_demo/src/main.c");
    AddSource(app, "examples/build_demo/src/greet.c");
    AddSource(app, "examples/build_demo/src/lib/sum.c");
    AddInclude(app, "examples/build_demo/include");
    return BuildDefault(ctx);
}
