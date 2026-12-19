// CCCC_FLAGS: -c build
// CCCC_EXPECT_STDERR: cannot be combined
//
// cccc build cannot be combined with VM/output options like -c.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    return BuildAll(ctx);
}
