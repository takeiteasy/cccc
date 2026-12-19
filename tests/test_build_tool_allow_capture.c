// CCCC_FLAGS: build --tool-allow=HaveTool
//
// CaptureCommand is gated by --tool-allow.
// With an allowlist that does NOT include "CaptureCommand", it must return
// NULL. The entry never calls Build* so its return value is the exit code
// directly.

#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    // "CaptureCommand" is NOT in the allowlist (only "HaveTool" is).
    const char *out = CaptureCommand(ctx, "echo should_not_run");
    return out == (void *)0 ? 42 : 1;
}
