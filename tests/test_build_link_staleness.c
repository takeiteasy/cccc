// CCCC_FLAGS: build --cache=build/test_link_staleness_cache --out-dir=build/test_link_staleness_out
// CCCC_EXPECT_STDOUT: \(up to date\) linkstale_app
// CCCC_EXPECT_STDOUT: link_staleness_ok
//
// link-step staleness. No target had any incremental check at the
// link/archive step before this; a native EXE relinked unconditionally
// every build even when every .o and the link command line were unchanged.
// Two Build() calls on the same target within one
// build_main (the serial run_graph dispatch path re-invokes build_target()
// unconditionally each call): the second must report the link step
// "(up to date)" and must not touch the binary at all.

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
    BuildTarget *app = Executable(ctx, "linkstale_app");
    AddSource(app, "examples/build_demo/src/main.c");
    AddSource(app, "examples/build_demo/src/greet.c");
    AddSource(app, "examples/build_demo/src/lib/sum.c");
    AddInclude(app, "examples/build_demo/include");

    if (Build(ctx, app) != 0)
        return 1;

    const char *binpath = TargetOutput(app);
    const char *ref     = "build/test_link_staleness_ref";
    wait_one_second();
    if (system("touch build/test_link_staleness_ref") != 0)
        return 1;
    wait_one_second();

    if (Build(ctx, app) != 0)
        return 1;

    if (newer(binpath, ref)) {
        printf("FAIL: binary relinked when nothing changed\n");
        return 1;
    }

    printf("link_staleness_ok\n");
    return 0;
}
