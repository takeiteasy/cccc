// The cccc command has the comptime engine on from the start. Not part of
// libcccc_comptime.a, where the host calls cc_enable_comptime.

#include "driver.h"
#include "tooling.h"

__attribute__((constructor)) static void enable(void) {
    cccc_comptime_tool = (CcComptimeTool){cccc_build_runtime_loaded,
                                          cccc_plugin_opt_get};
    cc_enable_comptime();
}
