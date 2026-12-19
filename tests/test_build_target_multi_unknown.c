// CCCC_FLAGS: build --target=real --target=nope
// CCCC_EXPECT_STDERR: --target 'nope' does not match any declared target
//
// One unknown name among several fails the run before anything is built.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *t = Executable(ctx, "real");
    AddSource(t, "examples/build_demo/src/main.c");
    return Build(ctx, t);
}
