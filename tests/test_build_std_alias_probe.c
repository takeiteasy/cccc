// CCCC_FLAGS: --std=c23 build --dry-run
// CCCC_EXPECT_STDOUT: -std=c2
//
// push_compile_flags (src/cccc/build.c) used to forward `--std=` to a
// cccc build native target's compiler byte-for-byte, with no probe -- so a
// build script run with `--std=c23` on a host cc that rejects strict
// `-std=c23` but accepts `-std=c2x` (e.g. GCC 13, the exact asymmetry
// fixed for the plain -c=native driver) failed the target with a confusing
// host-compiler error instead of a CCCC one.
//
// Fixed by routing cccc build targets through the same probed ladder (src/
// exec.c's cccc_resolve_host_std()), restricted to alias spellings of the
// NAMED standard, with the user's own c/gnu prefix preserved (unlike
// -c=native, a cccc build target compiles the user's own source, so there is
// no "always prefer gnu" reason to widen the dialect). Verified via dry-run
// (no compiler invoked) so this test needs no wrapper script: the assertion
// only checks that SOME `c23`/`c2x` spelling is what gets forwarded, which
// is host-portable regardless of which one the local host cc actually
// prefers.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *t = Executable(ctx, "app");
    AddSource(t, "examples/build_demo/src/main.c");
    return Build(ctx, t);
}
