#pragma once

#include "common.h"
#include "bytecode.h"

// exec.c: shared infrastructure for spawning host toolchain processes
// (cc/ar/ld), used by both a native build (main.c) and cccc build (build.c).
typedef struct {
    const char **data;
    int          len;
    int          cap;
} ArgVec;

void argv_push(ArgVec *args, const char *arg);
int run_argv(char *const argv[]);
int run_argv_env(char *const argv[], char *const envp[]);
// Optional fork and post-reap replacements for run_argv_env()'s child, set by
// the build driver so its signal forwarder knows the compiler child.
extern pid_t (*cc_run_fork)(void);
extern void (*cc_run_reap)(pid_t);
int run_argv_quiet(char *const argv[]);
// Whether `cc` links with `-l<lib>`.
bool cccc_host_has_library(const char *cc, const char *lib);

// Host `-std=` ladder: shared by
// a native build (src/cccc/main.c) and cccc build native targets (src/cccc/build.c). See the
// rationale comment above build_std_candidates() in src/core/exec.c.
enum {
    CCCC_STD_PROBE_EXPLICIT   = 1 << 0, // user named --std=: never descend
    CCCC_STD_PROBE_PREFER_GNU = 1 << 1, // try gnu<NN> before c<NN>
    CCCC_STD_PROBE_C11_FLOOR  = 1 << 2, // never resolve below C11
};
// First -std=<spelling> `cc` accepts for this (vm, flags) request, or NULL
// if none are. Memoized per (cc, flags).
const char *cccc_resolve_host_std(VirtualMachine *vm, const char *cc,
                                  int flags);
// Every spelling that request would try, as a human-readable comma list --
// for a "host compiler accepts none of these" diagnostic.
void cccc_host_std_spellings(VirtualMachine *vm, int flags, char *buf,
                             size_t n);
// Does `cc`, with no -std= forwarded at all, accept the C11 constructs the
// a native build serializer emits unconditionally? Memoized per cc.
bool cccc_host_default_has_c11(const char *cc);

//
// build.c (cccc build mode)
//
char *cccc_find_native_tool(const char *tool);
char *cccc_path_find_executable(
    const char *name); // silent PATH probe (no error print)
