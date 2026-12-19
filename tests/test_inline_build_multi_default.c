// CCCC_FLAGS: build --dry-run
// CCCC_EXPECT_STDOUT: mt_a
// CCCC_EXPECT_STDOUT: mt_b
//
// Two @build("default") factories: a build that names no target runs both, so
// both targets appear in the dry-run plan.

#include <cccc/building.h>
@build("default")
BuildTarget *mt_a(Builder *ctx) {
    BuildTarget *t = Executable(ctx, "mt_a");
    AddSourceStr(t, "mt_a.c", "int main(void) { return 0; }\n");
    return t;
}

@build("default")
BuildTarget *mt_b(Builder *ctx) {
    BuildTarget *t = Executable(ctx, "mt_b");
    AddSourceStr(t, "mt_b.c", "int main(void) { return 0; }\n");
    return t;
}
