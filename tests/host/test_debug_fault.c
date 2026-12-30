/*
 CCCC: Comprehensive C Compiler Companion

 Copyright (C) 2025 George Watson

 This program is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/

// A VM safety violation stops the debugger with DBG_STOP_FAULT, and `what`
// names the instruction that detected it.

#include "bytecode.h"
#include "vm_runtime.h"
#include "safety.h"
#include "tooling.h"
#include "tooling.h"

#include <stdio.h>
#include <string.h>

static int failed = 0;

#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        if (!(cond)) {                                                         \
            fprintf(stderr, "FAIL (%s:%d): ", __FILE__, __LINE__);             \
            fprintf(stderr, __VA_ARGS__);                                      \
            fprintf(stderr, "\n");                                             \
            failed = 1;                                                        \
        }                                                                      \
    } while (0)

static VirtualMachine vm;

static struct {
    int         stops;
    int         reason;
    char        what[32];
} seen;

// The fault retries when the stop returns; let the retry fail for real.
static void on_stop(VirtualMachine *v, const DbgStop *why) {
    v->flags |= CCCC_NO_DEBUG_ON_CRASH;
    seen.stops++;
    seen.reason = why->reason;
    snprintf(seen.what, sizeof seen.what, "%s", why->what ? why->what : "");
}

static const VmDebugHooks hooks = {.stop = on_stop};

static void expect_fault(const char *decl_src, const char *call,
                         const char *detector) {
    memset(&seen, 0, sizeof seen);
    CHECK(cc_repl_eval(&vm, decl_src, NULL) == 0, "declaration: %s", decl_src);
    long long v = 0;
    cc_repl_eval(&vm, call, &v);
    CHECK(seen.stops == 1 && seen.reason == DBG_STOP_FAULT,
          "%s: stops=%d reason=%d", call, seen.stops, seen.reason);
    CHECK(strcmp(seen.what, detector) == 0, "%s: what = '%s', expected '%s'",
          call, seen.what, detector);
}

static void run_case(uint64_t flags, const char *decl_src, const char *call,
                     const char *detector) {
    cc_init(&vm, CCCC_ENABLE_DEBUGGER | flags);
    init_mode_macros(&vm, NULL);
    register_stdlib_functions(&vm);
    cc_repl_init(&vm);
    vm.debug_hooks = &hooks;
    expect_fault(decl_src, call, detector);
    cc_destroy(&vm);
}

int main(void) {
    const char *smash = "int smash(void){ long long *fp = "
                        "__builtin_frame_address(0); fp[1] = 1; return 0; } "
                        "int outer(void){ int r = smash(); return r + 1; }";
    run_case(CCCC_STACK_CANARIES, smash, "outer()", "FRMEXIT");
    run_case(cc_safety_level_bits(3), smash, "outer()", "FRMEXIT");
    run_case(cc_safety_level_bits(3),
             "int oob(void){ int a[2]; volatile int i = 5; a[i] = 1; "
             "return 0; } int outer(void){ int r = oob(); return r + 1; }",
             "outer()", "CHKBS");
    return failed;
}
