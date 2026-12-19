// CCCC_FLAGS: build --dry-run
// CCCC_EXPECT_STDERR: SetTargetTriple is not supported on a CcccExecutable target
//
// companion to test_build_cccc_reject_cflag — the same declaration-time
// rejection covers SetTargetTriple (and SetProfile),
// neither of which a bare `cccc` can honour.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *app = CcccExecutable(ctx, "cccc_reject_triple");
    AddSource(app, "examples/build_demo/src/main.c");
    SetTargetTriple(app, "aarch64-linux-gnu");
    return BuildDefault(ctx);
}
