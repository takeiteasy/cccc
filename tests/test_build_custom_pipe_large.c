// CCCC_FLAGS: build
// CCCC_EXPECT_STDOUT: build succeeded
//
// eval_pipeline forked and waited on one stage at a time
// command_execute() forks *and* waitpid()s before the next stage is even
// forked. A stage writing more than one pipe buffer's worth of output
// (~16KB macOS / 64KB Linux) blocks in write() with nobody yet forked to
// read it, and the shell blocks right behind it in waitpid(): `a | b`
// deadlocked the whole build on any non-trivial payload. This generates a
// payload well past that threshold and moves it through a two-stage
// pipeline; a regression here hangs (caught by the suite's test timeout)
// rather than failing cleanly, so this only proves anything if it
// completes at all.
//
// This exercises a finite payload through a two-stage pipeline where both
// stages terminate on their own. The infinite-producer / early-exiting-
// reader shape (`yes | head`) is covered separately by
// test_build_custom_pipe_early_exit.c.
//
// Scratch files use a unique `cccc_test_1322_*.txt` prefix (this suite's cwd
// is the repo root, not an isolated per-test tmp dir, so a collision with
// another test's scratch name is possible) and are removed by the final
// `cleanup` step below on a passing run.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    RunCustom(ctx, "seed",
              "head -c 300000 /dev/urandom > cccc_test_1322_big.txt");
    RunCustom(ctx, "pipe",
              "cat cccc_test_1322_big.txt | cat > cccc_test_1322_copy.txt");
    RunCustom(ctx, "verify",
              "cmp cccc_test_1322_big.txt cccc_test_1322_copy.txt");
    RunCustom(ctx, "cleanup",
              "rm -f cccc_test_1322_big.txt cccc_test_1322_copy.txt");
    return BuildDefault(ctx);
}
