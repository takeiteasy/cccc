// CCCC_FLAGS: build --dry-run
// CCCC_EXPECT_STDERR: AddCFlag is not supported on a CcccObject target
//
// A CcccObject is not linked and takes no host-cc flags, so AddCFlag on it is a
// declaration-time error.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *other = CcccObject(ctx, "cccc_object_reject_other");
    AddSource(other, "examples/build_demo/src/lib/sum.c");
    BuildTarget *obj = CcccObject(ctx, "cccc_object_reject_addcflag");
    AddSource(obj, "examples/build_demo/src/lib/sum.c");
    AddCFlag(obj, "-Wall");
    return BuildDefault(ctx);
}
