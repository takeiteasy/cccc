// CCCC_FLAGS: build --dry-run --profile=release
// CCCC_EXPECT_STDOUT: -O2
// CCCC_EXPECT_STDOUT: -DNDEBUG
//
// --profile=release prepends -O2 and -DNDEBUG.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *t = Executable(ctx, "app");
    AddSource(t, "src/cccc/main.c");
    return BuildDefault(ctx);
}
