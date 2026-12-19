// CCCC_FLAGS: build --dry-run
// CCCC_EXPECT_STDOUT: build succeeded \(3 targets, 0 errors\)
//
// Smoke test for cccc build mode: declares a static lib, a dynamic lib, and an
// executable linking both, then dry-runs the host runner (prints the toolchain
// command lines without spawning cc/ar/ld). Exercises topo-sort, all three
// target kinds, dependency linking and define forwarding deterministically.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *core = StaticLib(ctx, "core");
    AddSource(core, "src/lib/sum.c");
    AddInclude(core, "include");

    BuildTarget *greet = DynamicLib(ctx, "greet");
    AddSource(greet, "src/greet.c");
    AddInclude(greet, "include");

    BuildTarget *app = Executable(ctx, "app");
    AddSource(app, "src/cccc/main.c");
    AddInclude(app, "include");
    AddDefine(app, "GREET_DEFAULT", "\"world\"");
    LinkWith(app, core);
    LinkWith(app, greet);

    return BuildDefault(ctx);
}
