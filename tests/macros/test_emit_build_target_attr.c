// CCCC_FLAGS: build --dry-run --target=emitted_factory
// CCCC_EXPECT_STDOUT: emitted_source\.c
// @build inside emit blocks must be registered
// and selectable via --target.
//
// Executable/AddSource are preprocessor macros, so we use their underlying
// builtins directly inside the emit block where macro expansion is bypassed.

#include <cccc/building.h>
#pragma cccc comptime include <cccc/reflection.h>
BuildTarget *__builtin_build_executable(Builder *ctx, const char *name);
void __builtin_build_add_source(BuildTarget *t, const char *path);

#pragma cccc comptime begin
#pragma cccc emit begin
[[cccc::build]]
BuildTarget *emitted_factory(Builder *ctx) {
    BuildTarget *t = __builtin_build_executable(ctx, "emitted_app");
    __builtin_build_add_source(t, "emitted_source.c");
    return t;
}
#pragma cccc emit end
#pragma cccc comptime end
