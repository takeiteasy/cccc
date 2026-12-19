// CCCC_FLAGS: build --cache=build/test_cccc_cache_cache --out-dir=build/test_cccc_cache_out
// CCCC_EXPECT_STDOUT: \(up to date\) cccc_cache_app
// CCCC_EXPECT_STDOUT: cccc_cache_ok
//
// a CcccExecutable target caches per target (there is no per-source
// .o). Two Build() calls on the same target within one build_main: the
// second must report the target "(up to date)" and must not touch the
// binary. Mirrors test_build_link_staleness's double-Build pattern.

#include <cccc/building.h>
#include <stdio.h>
#include <stdlib.h>
#include <threads.h>

// True when `a` is newer than `b` by file mtime.
static int newer(const char *a, const char *b) {
    char cmd[1200];
    snprintf(cmd, sizeof cmd, "test \"%s\" -nt \"%s\"", a, b);
    return system(cmd) == 0;
}

static void wait_one_second(void) {
    struct timespec ts = {1, 200000000};
    thrd_sleep(&ts, 0);
}

int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *app = CcccExecutable(ctx, "cccc_cache_app");
    AddSource(app, "examples/build_demo/src/main.c");
    AddSource(app, "examples/build_demo/src/greet.c");
    AddSource(app, "examples/build_demo/src/lib/sum.c");
    AddInclude(app, "examples/build_demo/include");

    if (Build(ctx, app) != 0)
        return 1;
    const char *binpath = TargetOutput(app);
    const char *ref     = "build/test_cccc_cache_ref";
    wait_one_second();
    if (system("touch build/test_cccc_cache_ref") != 0)
        return 1;
    wait_one_second();

    if (Build(ctx, app) != 0)
        return 1;

    if (newer(binpath, ref)) {
        printf("FAIL: cccc target rebuilt when nothing changed\n");
        return 1;
    }
    printf("cccc_cache_ok\n");
    return 0;
}
