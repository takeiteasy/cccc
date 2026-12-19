// CCCC_FLAGS: build
// CCCC_EXPECT_STDOUT: build succeeded
//
// regression test for the vendored RunCustom shell's `||` operator.
// `false || true` must parse (previously `||` lexed as two SHELL_TOKEN_PIPE
// tokens and there was no SHELL_AST_OR at all) and the right-hand side must
// run because the left-hand side failed.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *step = RunCustom(ctx, "ortest", "false || true");
    return BuildDefault(ctx);
}
