// CCCC_FLAGS: build --list-targets
// CCCC_EXPECT_STDOUT: make_lib
// CCCC_EXPECT_STDOUT: make_app
//
// --list prints the names of all [[cccc::build]] factories
// and exits without invoking build_main.

#include <cccc/building.h>
[[cccc::build]]
BuildTarget *make_lib(Builder *ctx) {
    BuildTarget *t = StaticLib(ctx, "mylib");
    AddSource(t, "lib.c");
    return t;
}

[[cccc::build]]
BuildTarget *make_app(Builder *ctx) {
    BuildTarget *t = Executable(ctx, "myapp");
    AddSource(t, "main.c");
    return t;
}

int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    // Should NOT run with --list.
    return BuildDefault(ctx);
}
