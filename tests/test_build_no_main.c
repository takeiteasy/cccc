// CCCC_FLAGS: build --dry-run
// CCCC_EXPECT_STDOUT: build succeeded
// CCCC_REJECT_STDOUT: main\(\) ran
//
// A script with @build factories may define main() alongside them: main() is
// the program's, and the build never calls it. Proven by giving main() an
// observable side effect (a stdout marker) and a nonzero return: if the runner
// invoked it, the marker would show up or the build would fail.

#include <cccc/building.h>
#include <stdio.h>

@build("default")
BuildTarget *no_main_demo(Builder *ctx) {
    BuildTarget *t = Executable(ctx, "no_main_demo");
    AddSourceStr(t, "no_main_demo.c", "int main(void) { return 0; }\n");
    return t;
}

int main(void) {
    printf("main() ran\n");
    return 1;
}
