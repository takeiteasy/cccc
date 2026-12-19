// CCCC_FLAGS: build --dry-run --target=app_factory
// CCCC_EXPECT_STDOUT: factory_app\.c
// CCCC_REJECT_STDOUT: entry_main\.c
//
// When --target=NAME matches a @build factory, the factory is invoked
// directly and main() is skipped entirely.  The dry-run output must contain
// the factory's source and must NOT contain main()'s source.

#include <cccc/building.h>
[[cccc::build]]
BuildTarget *app_factory(Builder *ctx) {
    BuildTarget *t = Executable(ctx, "app_from_factory");
    AddSource(t, "factory_app.c");
    return t;
}

int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    // This must NOT run when --target=app_factory matches the factory.
    BuildTarget *t = Executable(ctx, "from_entry");
    AddSource(t, "entry_main.c");
    return BuildDefault(ctx);
}
