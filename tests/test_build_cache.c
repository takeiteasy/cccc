// CCCC_FLAGS: build --out-dir=build/test_cache_out --cache
// CCCC_EXPECT_STDOUT: build succeeded \(1 target, 0 errors\)
//
// Smoke test for --cache (no explicit path): the runner should enable
// incremental caching with the default cache dir (<out-dir>/.cccc-cache) and
// still produce a working build.  Uses the same demo sources as
// test_build_jobs.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    const char  *inc = "examples/build_demo/include";

    BuildTarget *app = Executable(ctx, "cache_app");
    AddSource(app, "examples/build_demo/src/lib/sum.c");
    AddSource(app, "examples/build_demo/src/greet.c");
    AddSource(app, "examples/build_demo/src/main.c");
    AddInclude(app, inc);

    return BuildDefault(ctx);
}
