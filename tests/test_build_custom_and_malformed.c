// CCCC_FLAGS: build
// CCCC_EXPECT_STDERR: custom step 'badcmd' failed
//
// a trailing `&&` with no right-hand command is malformed and must
// fail the build (not silently succeed). Guards the shell_eval_parser NULL
// path: a parse failure must propagate as a non-zero exit, never as a
// quietly-successful no-op.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *step = RunCustom(ctx, "badcmd", "echo a &&");
    return BuildDefault(ctx);
}
