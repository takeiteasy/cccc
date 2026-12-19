// CCCC_FLAGS: build --dry-run
// CCCC_EXPECT_STDOUT: -- -framework CoreFoundation -lm
//
// AddLdFlag and AddFramework on a CcccExecutable forward to the host link line
// as words after --, in declaration order.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *app = CcccExecutable(ctx, "cccc_link_words");
    AddSource(app, "examples/build_demo/src/main.c");
    AddFramework(app, "CoreFoundation");
    AddLdFlag(app, "-lm");
    return BuildDefault(ctx);
}
