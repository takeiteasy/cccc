// CCCC_FLAGS: build --dry-run
// CCCC_EXPECT_STDOUT: -c -o .*obj/cccc_object_dry\.o
// CCCC_EXPECT_STDOUT: -DX=1
// CCCC_EXPECT_STDOUT: build succeeded \(1 target, 0 errors\)
// CCCC_REJECT_STDOUT: bin/
// CCCC_REJECT_STDOUT: [[:space:]]-l
//
// A CcccObject lowers to one `cccc -c` step that carries the
// compile-side options only.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *obj = CcccObject(ctx, "cccc_object_dry");
    AddSource(obj, "examples/build_demo/src/lib/sum.c");
    AddInclude(obj, "examples/build_demo/include");
    AddDefine(obj, "X", "1");
    return BuildDefault(ctx);
}
