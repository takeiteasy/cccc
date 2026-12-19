// CCCC_FLAGS: build --out-dir=build/test_cache_path_out --cache=build/test_cache_path_dir
// CCCC_EXPECT_STDOUT: build succeeded \(1 target, 0 errors\)
//
// Smoke test for --cache=PATH (explicit cache directory): verifies that
// an explicit cache path is accepted and the build completes successfully.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    const char  *inc = "examples/build_demo/include";

    BuildTarget *app = Executable(ctx, "cache_path_app");
    AddSource(app, "examples/build_demo/src/lib/sum.c");
    AddSource(app, "examples/build_demo/src/greet.c");
    AddSource(app, "examples/build_demo/src/main.c");
    AddInclude(app, inc);

    return BuildDefault(ctx);
}
