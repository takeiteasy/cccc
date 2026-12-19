// CCCC_FLAGS: build
// CCCC_EXPECT_STDERR: the only option is "default"
//
// Negative test: @build takes no argument but "default".

#include <cccc/building.h>
@build("fast")
BuildTarget *t(Builder *ctx) {
    return Executable(ctx, "a");
}
