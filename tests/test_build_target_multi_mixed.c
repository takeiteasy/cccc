// CCCC_FLAGS: build --target=app --target=other
// CCCC_EXPECT_STDERR: mixes factory names with other targets
//
// A factory name cannot be combined with a plain target name.

#include <cccc/building.h>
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
