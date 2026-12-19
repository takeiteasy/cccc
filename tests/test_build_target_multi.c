// CCCC_FLAGS: build --dry-run --target=core --target=greet
// CCCC_EXPECT_STDOUT: ar rcs
// CCCC_EXPECT_STDOUT: greet\.c
// CCCC_REJECT_STDOUT: myapp
//
// Every --target is built; the target left unnamed is not.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *core = StaticLib(ctx, "core");
    AddSource(core, "examples/build_demo/src/lib/sum.c");

    BuildTarget *greet = DynamicLib(ctx, "greet");
    AddSource(greet, "examples/build_demo/src/greet.c");

    BuildTarget *app = Executable(ctx, "myapp");
    AddSource(app, "examples/build_demo/src/main.c");
    LinkWith(app, core);
    LinkWith(app, greet);

    return BuildDefault(ctx);
}
