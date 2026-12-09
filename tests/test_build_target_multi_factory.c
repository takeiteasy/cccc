// CCCC_FLAGS: --build --build-dry-run --build-target=first --build-target=second
// CCCC_EXPECT_STDOUT: factory_first\.c
// CCCC_EXPECT_STDOUT: factory_second\.c
// CCCC_REJECT_STDOUT: factory_third\.c
//
// Several factory names each run their factory; the others do not.

[[cccc::build_target]]
BuildTarget *first(Builder *ctx) {
    BuildTarget *t = Executable(ctx, "first_app");
    AddSource(t, "factory_first.c");
    return t;
}

[[cccc::build_target]]
BuildTarget *second(Builder *ctx) {
    BuildTarget *t = Executable(ctx, "second_app");
    AddSource(t, "factory_second.c");
    return t;
}

[[cccc::build_target]]
BuildTarget *third(Builder *ctx) {
    BuildTarget *t = Executable(ctx, "third_app");
    AddSource(t, "factory_third.c");
    return t;
}
