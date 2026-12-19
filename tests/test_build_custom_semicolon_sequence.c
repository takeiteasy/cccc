// CCCC_FLAGS: build
// CCCC_EXPECT_STDOUT: a.*b
//
// regression test for the vendored RunCustom shell's `;` operator.
// full_command() checked the token after `;` before consuming the `;` token
// itself (the same bug class as `&&`), so `echo a; echo b` always failed to
// parse. Verify both commands run, in order.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *step = RunCustom(ctx, "semitest", "echo a; echo b");
    return BuildDefault(ctx);
}
