// CCCC_FLAGS: --deps-file=build/deps_file_reject.d build --dry-run
// CCCC_EXPECT_STDERR: --deps-file requires a native build
//
// --deps-file only makes sense for a mode that opens the full source
// + header set and then exits without running the VM (a native compile / -m /
// -c=generated). In any other mode — here cccc build — it must hard-error
// rather than be silently ignored.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    return BuildDefault(ctx);
}
