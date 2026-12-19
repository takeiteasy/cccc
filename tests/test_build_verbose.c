// CCCC_FLAGS: build --out-dir=build/test_verbose_out --verbose
// CCCC_EXPECT_STDOUT: >> target 'verbose_app' \[executable
//
// --verbose emits a per-target header before each target is compiled.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *app = Executable(ctx, "verbose_app");
    AddSource(app, "examples/build_demo/src/main.c");
    AddSource(app, "examples/build_demo/src/greet.c");
    AddSource(app, "examples/build_demo/src/lib/sum.c");
    AddInclude(app, "examples/build_demo/include");
    return BuildDefault(ctx);
}
