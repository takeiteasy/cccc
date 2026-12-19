// CCCC_FLAGS: build --dry-run
// CCCC_EXPECT_STDERR: AddCFlag is not supported on a CcccExecutable target
//
// a bare `cccc` takes only -I/-D/-U/-L/-l/--std= and has no
// host-cc flag pass-through, so silently dropping AddCFlag("-Wall") would be
// a quiet correctness change. It must hard-error naming the call.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *app = CcccExecutable(ctx, "cccc_reject_cflag");
    AddSource(app, "examples/build_demo/src/main.c");
    AddCFlag(app, "-Wall");
    return BuildDefault(ctx);
}
