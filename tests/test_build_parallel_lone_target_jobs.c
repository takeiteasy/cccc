// CCCC_FLAGS: build --out-dir=build/test_lonepar_out --jobs=4
// CCCC_EXPECT_STDOUT: build succeeded \(1 target, 0 errors\)
//
// Regression guard for target-level parallelism: a single target with
// multiple sources and -j4 must still use source-level parallelism
// (runs in-process, not forked with jobs=1).  Correctness only; timing is not
// asserted.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *app = Executable(ctx, "lone_app");
    AddSource(app, "examples/build_demo/src/lib/sum.c");
    AddSource(app, "examples/build_demo/src/greet.c");
    AddSource(app, "examples/build_demo/src/main.c");
    AddInclude(app, "examples/build_demo/include");
    return BuildDefault(ctx);
}
