// CCCC_FLAGS: --build --build-dry-run
// CCCC_EXPECT_STDOUT: emitted_default
// Ticket #610: a @build factory inside an emit block must be registered and
// run by the build runner.

BuildTarget *__builtin_build_executable(Builder *ctx, const char *name);

#pragma cccc comptime begin
#pragma cccc emit begin
@build("default")
BuildTarget *emitted_build_fn(Builder *ctx) {
    return __builtin_build_executable(ctx, "emitted_default");
}
#pragma cccc emit end
#pragma cccc comptime end
