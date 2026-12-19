// CCCC_FLAGS: build
// CCCC_EXPECT_STDERR: no default target
//
// Negative test: with several @build factories and none marked default, a
// build that names no target is an error that lists the factories.

#include <cccc/building.h>
@build
BuildTarget *build_a(Builder *ctx) {
    return Executable(ctx, "a");
}

@build
BuildTarget *build_b(Builder *ctx) {
    return Executable(ctx, "b");
}
