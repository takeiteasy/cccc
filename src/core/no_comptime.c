// What cccc.h declares of the comptime engine, for a host without it. The
// engine's own definitions (src/cccc/comptime_args.c) win over these.

#include "cccc.h"

__attribute__((weak)) bool cc_enable_comptime(void) {
    return false;
}

__attribute__((weak)) bool cc_comptime_allow(VirtualMachine *vm,
                                             const char     *classes) {
    (void)vm;
    (void)classes;
    return false;
}
