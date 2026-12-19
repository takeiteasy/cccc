// CCCC_FLAGS: build --dry-run --target=first --target=second
// CCCC_EXPECT_STDOUT: factory_first\.c
// CCCC_EXPECT_STDOUT: factory_second\.c
// CCCC_REJECT_STDOUT: factory_third\.c
//
// Several factory names each run their factory; the others do not.

#include <cccc/building.h>
[[cccc::build]]
BuildTarget *first(Builder *ctx) {
    BuildTarget *t = Executable(ctx, "first_app");
    AddSource(t, "factory_first.c");
    return t;
}

[[cccc::build]]
BuildTarget *second(Builder *ctx) {
    BuildTarget *t = Executable(ctx, "second_app");
    AddSource(t, "factory_second.c");
    return t;
}

[[cccc::build]]
BuildTarget *third(Builder *ctx) {
    BuildTarget *t = Executable(ctx, "third_app");
    AddSource(t, "factory_third.c");
    return t;
}
