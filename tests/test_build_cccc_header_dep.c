// CCCC_FLAGS: build --cache=build/test_cccc_hdrdep_cache --out-dir=build/test_cccc_hdrdep_out
// CCCC_EXPECT_STDOUT: \(up to date\) cccc_hdrdep_app
// CCCC_EXPECT_STDOUT: hdrdep_ok
//
// a CcccExecutable target now tracks the headers its sources #include
// automatically, via `cccc --deps-file=...`, so a header
// that was never declared with AddInput() still invalidates the cached
// binary. Three Build() calls: (1) fresh compile, (2) no change -> the
// target reports "(up to date)", (3) after an *undeclared* header is
// rewritten -> the target must recompile.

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
    WriteFile(ctx, "build/gen/hdrdep.h", "#define HDRDEP_VAL 42\n");
    WriteFile(ctx, "build/gen/hdrdep_main.c",
              "#include \"hdrdep.h\"\n"
              "int main(void) { return HDRDEP_VAL - 42; }\n");

    BuildTarget *app = CcccExecutable(ctx, "cccc_hdrdep_app");
    AddSource(app, "build/gen/hdrdep_main.c");
    AddInclude(app, "build/gen");
    // Deliberately NO AddInput(app, "build/gen/hdrdep.h").

    if (Build(ctx, app) != 0)
        return 1;
    const char *binpath = TargetOutput(app);
    const char *ref     = "build/test_cccc_hdrdep_ref";
    wait_one_second();
    if (system("touch build/test_cccc_hdrdep_ref") != 0)
        return 1;
    wait_one_second();

    if (Build(ctx, app) != 0)
        return 1;
    if (newer(binpath, ref)) {
        printf("FAIL: cccc target rebuilt when nothing changed\n");
        return 1;
    }

    // Advance the clock past the 1s mtime resolution the staleness check
    // uses, then change a header the target never declared.
    wait_one_second();
    WriteFile(ctx, "build/gen/hdrdep.h", "#define HDRDEP_VAL 42 /* touched */\n");

    if (Build(ctx, app) != 0)
        return 1;
    if (!newer(binpath, ref)) {
        printf("FAIL: cccc target not rebuilt after an undeclared header "
               "changed\n");
        return 1;
    }

    printf("hdrdep_ok\n");
    return 0;
}
