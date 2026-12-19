// CCCC_FLAGS: build --dry-run
// CCCC_EXPECT_STDOUT: bt_demo
//
// A @build("default") factory alongside main(): the build runs the factory and
// leaves main() alone.

#include <cccc/building.h>
#include <stdio.h>

int main(void) {
    printf("hello\n");
    return 0;
}

@build("default") BuildTarget *bt_demo(Builder *ctx) {
    BuildTarget *t = Executable(ctx, "bt_demo");
    AddSourceStr(t, "bt_demo.c", "int main(void) { return 0; }\n");
    return t;
}
