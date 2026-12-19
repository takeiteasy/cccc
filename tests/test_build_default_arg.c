// CCCC_FLAGS: build --dry-run --target=my_target
// CCCC_EXPECT_STDOUT: bin/app
//
// A factory is selected by name; @build("default") is the marker for the one
// a build without a target runs. Dry-run prints the returned target's output.

#include <cccc/building.h>
@build("default")
BuildTarget *my_target(Builder *ctx) {
    BuildTarget *t = Executable(ctx, "app");
    AddSource(t, "examples/build_demo/src/main.c");
    AddSource(t, "examples/build_demo/src/greet.c");
    AddSource(t, "examples/build_demo/src/lib/sum.c");
    AddInclude(t, "examples/build_demo/include");
    return t;
}
