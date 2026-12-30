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

 The idea of a small VM for C comes from c4 by Robert Swierczek (rswier/c4) and
 the write-a-C-interpreter tutorial by Jinzhou Zhang
 (lotabout/write-a-C-interpreter). No code of either is used.
*/

#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"
#include "debug.h"
#include "host.h"
#include "race.h"
#include "safety.h"
#include "exec.h"
#include <fenv.h>   // host fenv.h, cc_run's pre-execution reset
#if !defined(_WIN32) && !defined(_WIN64)
#include <dirent.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#endif

// Global pointer to the currently executing VM instance.
// Set at the start of cc_run_at and cleared on return.
// Used by FFI shims (e.g. __cccc_pc_to_name) that need to reach the live VM
// without an explicit vm parameter, mirroring the __builtin_current_vm pattern.
// Protected by the recursive GIL (cccc_gil_acquire/release), so this is safe
// even when multiple VMs run sequentially in a process.
VirtualMachine *cc_running_vm = NULL;

const ComptimeVmHooks *cc_comptime_hooks_default; // installed by the engine
const IncludeResolver *cc_include_resolver_default; // installed by url_fetch.c

volatile sig_atomic_t cc_safe_point_pending;

void cc_request_safe_point(void) {
    cc_safe_point_pending = 1;
    __atomic_store_n(&_cccc_any_pending, 1, __ATOMIC_RELAXED);
}

#define CCCC_DYN_TOKEN_BASE (-0x4a434300LL)

static void cccc_set_dyn_error(VirtualMachine *vm, const char *fmt, ...) {
    if (!vm)
        return;
    free(vm->dyn_error);
    vm->dyn_error = NULL;

    va_list ap;
    va_start(ap, fmt);
    va_list ap2;
    va_copy(ap2, ap);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n >= 0) {
        vm->dyn_error = malloc((size_t)n + 1);
        if (vm->dyn_error)
            vsnprintf(vm->dyn_error, (size_t)n + 1, fmt, ap2);
    }
    va_end(ap2);
}

static void cccc_clear_dyn_error(VirtualMachine *vm) {
    if (!vm)
        return;
    free(vm->dyn_error);
    vm->dyn_error = NULL;
}

static DynamicLibrary *
cccc_find_dynamic_library(VirtualMachine *vm, long long token, int *idx_out) {
    if (!vm)
        return NULL;
    for (int i = 0; i < vm->dynlib_count; i++) {
        if (vm->dynlibs[i].token == token && !vm->dynlibs[i].is_closed) {
            if (idx_out)
                *idx_out = i;
            return &vm->dynlibs[i];
        }
    }
    return NULL;
}

DynamicSymbol *cccc_find_dynamic_symbol(VirtualMachine *vm, long long token) {
    if (!vm)
        return NULL;
    for (int i = 0; i < vm->dynsym_count; i++) {
        DynamicSymbol *sym = &vm->dynsyms[i];
        if (sym->token == token && sym->is_live)
            return sym;
    }
    return NULL;
}

static int cccc_add_dynamic_library(VirtualMachine *vm, void *handle,
                                    const char *path) {
    if (vm->dynlib_count >= vm->dynlib_capacity) {
        int new_cap = vm->dynlib_capacity ? vm->dynlib_capacity * 2 : 16;
        DynamicLibrary *new_libs =
            realloc(vm->dynlibs, (size_t)new_cap * sizeof(DynamicLibrary));
        if (!new_libs) {
            cccc_set_dyn_error(vm,
                               "dynamic library registry allocation failed");
            return 0;
        }
        vm->dynlibs         = new_libs;
        vm->dynlib_capacity = new_cap;
    }

    int token = CCCC_DYN_TOKEN_BASE - vm->dyn_next_token++;
    vm->dynlibs[vm->dynlib_count++] = (DynamicLibrary){
        .handle            = handle,
        .path              = path ? strdup(path) : NULL,
        .token             = token,
        .live_symbol_count = 0,
        .is_closed         = 0,
    };
    return token;
}

static int cccc_add_dynamic_symbol(VirtualMachine *vm, int lib_idx,
                                   void *func_ptr, const char *name) {
    if (vm->dynsym_count >= vm->dynsym_capacity) {
        int new_cap = vm->dynsym_capacity ? vm->dynsym_capacity * 2 : 32;
        DynamicSymbol *new_syms =
            realloc(vm->dynsyms, (size_t)new_cap * sizeof(DynamicSymbol));
        if (!new_syms) {
            cccc_set_dyn_error(vm, "dynamic symbol registry allocation failed");
            return 0;
        }
        vm->dynsyms         = new_syms;
        vm->dynsym_capacity = new_cap;
    }

    int token = CCCC_DYN_TOKEN_BASE - vm->dyn_next_token++;
    vm->dynsyms[vm->dynsym_count++] = (DynamicSymbol){
        .func_ptr      = func_ptr,
        .name          = name ? strdup(name) : NULL,
        .token         = token,
        .library_index = lib_idx,
        .is_live       = 1,
    };
    vm->dynlibs[lib_idx].live_symbol_count++;
    return token;
}

long long cccc_rt_dlopen(VirtualMachine *vm, const char *path, int mode) {
    if (!vm)
        return 0;
    if (vm->comptime_hooks)
        vm->comptime_hooks->enforce(vm, NULL, "dlopen");
    cccc_clear_dyn_error(vm);
    if (vm->disable_all_ffi) {
        cccc_set_dyn_error(vm, "dlopen disabled by -fno-ffi");
        return 0;
    }

#if defined(_WIN32) || defined(_WIN64)
    (void)mode;
    HMODULE handle = path ? LoadLibraryA(path) : GetModuleHandleA(NULL);
    if (!handle) {
        cccc_set_dyn_error(vm, "dlopen failed: error code %lu",
                           (unsigned long)GetLastError());
        return 0;
    }
    return cccc_add_dynamic_library(vm, (void *)handle, path);
#else
    void *handle = dlopen(path, mode ? mode : RTLD_LAZY);
    if (!handle) {
        const char *err = dlerror();
        cccc_set_dyn_error(vm, "%s", err ? err : "dlopen failed");
        return 0;
    }
    return cccc_add_dynamic_library(vm, handle, path);
#endif
}

long long cccc_rt_dlsym(VirtualMachine *vm, long long handle_token,
                        const char *symbol) {
    if (!vm || !symbol) {
        cccc_set_dyn_error(vm, "dlsym requires a symbol name");
        return 0;
    }
    if (vm->comptime_hooks)
        vm->comptime_hooks->enforce(vm, NULL, "dlsym");
    cccc_clear_dyn_error(vm);

    int             lib_idx = -1;
    DynamicLibrary *lib = cccc_find_dynamic_library(vm, handle_token, &lib_idx);
    if (!lib) {
        cccc_set_dyn_error(vm, "invalid dynamic library handle");
        return 0;
    }

#if defined(_WIN32) || defined(_WIN64)
    void *ptr = (void *)GetProcAddress((HMODULE)lib->handle, symbol);
    if (!ptr) {
        cccc_set_dyn_error(vm, "dlsym failed for '%s': error code %lu", symbol,
                           (unsigned long)GetLastError());
        return 0;
    }
#else
    dlerror();
    void       *ptr = dlsym(lib->handle, symbol);
    const char *err = dlerror();
    if (err) {
        cccc_set_dyn_error(vm, "%s", err);
        return 0;
    }
#endif

    // Apply FFI policy checks at lookup time so denied symbols cannot be
    // obtained as callable function pointers.
    if (vm->disable_all_ffi) {
        cccc_set_dyn_error(vm, "dlsym blocked: all FFI calls are disabled");
        return 0;
    }
    if (vm->ffi_allow_count > 0 &&
        !cccc_ffi_name_in_list(vm->ffi_allow_list, vm->ffi_allow_count,
                               symbol)) {
        cccc_set_dyn_error(vm, "dlsym blocked: '%s' not in --ffi-allow list",
                           symbol);
        return 0;
    }
    if (vm->ffi_allow_count == 0 &&
        cccc_ffi_name_in_list(vm->ffi_deny_list, vm->ffi_deny_count, symbol)) {
        cccc_set_dyn_error(vm, "dlsym blocked: '%s' is in --ffi-deny list",
                           symbol);
        return 0;
    }

    return cccc_add_dynamic_symbol(vm, lib_idx, ptr, symbol);
}

long long cccc_rt_dlclose(VirtualMachine *vm, long long handle_token) {
    if (!vm)
        return -1;
    cccc_clear_dyn_error(vm);

    int             lib_idx = -1;
    DynamicLibrary *lib = cccc_find_dynamic_library(vm, handle_token, &lib_idx);
    (void)lib_idx;
    if (!lib) {
        cccc_set_dyn_error(vm, "invalid dynamic library handle");
        return -1;
    }
    if (lib->live_symbol_count > 0) {
        cccc_set_dyn_error(vm,
                           "cannot dlclose handle with live callable symbols");
        return -1;
    }

#if defined(_WIN32) || defined(_WIN64)
    if (lib->path && !FreeLibrary((HMODULE)lib->handle)) {
        cccc_set_dyn_error(vm, "dlclose failed: error code %lu",
                           (unsigned long)GetLastError());
        return -1;
    }
#else
    if (dlclose(lib->handle) != 0) {
        const char *err = dlerror();
        cccc_set_dyn_error(vm, "%s", err ? err : "dlclose failed");
        return -1;
    }
#endif
    lib->is_closed = 1;
    return 0;
}

long long cccc_rt_dlerror(VirtualMachine *vm) {
    if (!vm || !vm->dyn_error)
        return 0;
    return (long long)vm->dyn_error;
}

#include "ops.c"

// The counts are heap-allocated: inline they made VirtualMachine ~500 KB.
// Trigram tables are OP_COUNT^3 counters; an allocation failure only drops
// the trigram section.
static VmProfileCounts *profile_counts_new(void) {
    VmProfileCounts *p = calloc(1, sizeof(VmProfileCounts));
    if (p)
        p->trigram_counts =
            calloc((size_t)OP_COUNT * OP_COUNT * OP_COUNT, sizeof(uint64_t));
    return p;
}

static void profile_counts_free(VmProfileCounts *p) {
    if (p)
        free(p->trigram_counts);
    free(p);
}

void cc_vm_profile_enable(VirtualMachine *vm) {
    if (vm->vm_profile_enabled)
        return;
    vm->vm_profile_run      = profile_counts_new();
    vm->vm_profile_comptime = profile_counts_new();
    if (!vm->vm_profile_run || !vm->vm_profile_comptime) {
        profile_counts_free(vm->vm_profile_run);
        profile_counts_free(vm->vm_profile_comptime);
        vm->vm_profile_run      = NULL;
        vm->vm_profile_comptime = NULL;
        return;
    }
    vm->vm_profile_enabled = true;
}

static void print_profile_counts(FILE *f, const VmProfileCounts *p) {
    if (p->total == 0)
        return;

    bool printed[OP_COUNT] = {0};
    for (;;) {
        int best = -1;
        for (int op = 0; op < OP_COUNT; op++) {
            if (printed[op] || p->counts[op] == 0)
                continue;
            if (best < 0 || p->counts[op] > p->counts[best])
                best = op;
        }
        if (best < 0)
            break;
        printed[best]    = true;

        const char *name = cc_opcode_name(best);
        double      pct  = (double)p->counts[best] * 100.0 / (double)p->total;
        fprintf(f, "%-12s %12llu %6.2f%%\n", name ? name : "UNKNOWN",
                (unsigned long long)p->counts[best], pct);
    }

    fprintf(f, "\nVM opcode bigram profile (top 25)\n");
    fprintf(f, "total_transitions: %llu\n",
            (unsigned long long)p->bigram_total);
    if (p->bigram_total == 0)
        return;

    bool *bg_printed = calloc((size_t)OP_COUNT * OP_COUNT, sizeof(bool));
    if (!bg_printed)
        return;
    for (int shown = 0; shown < 25; shown++) {
        int best = -1;
        for (int i = 0; i < OP_COUNT * OP_COUNT; i++) {
            if (bg_printed[i] || p->bigram_counts[i] == 0)
                continue;
            if (best < 0 || p->bigram_counts[i] > p->bigram_counts[best])
                best = i;
        }
        if (best < 0)
            break;
        bg_printed[best] = true;

        const char *pn   = cc_opcode_name(best / OP_COUNT);
        const char *cn   = cc_opcode_name(best % OP_COUNT);
        double      bpct =
            (double)p->bigram_counts[best] * 100.0 / (double)p->bigram_total;
        fprintf(f, "%-12s %-12s %12llu %6.2f%%\n", pn ? pn : "UNKNOWN",
                cn ? cn : "UNKNOWN", (unsigned long long)p->bigram_counts[best],
                bpct);
    }
    free(bg_printed);
}

// The comptime section is printed when comptime ran or when there is no run
// section, so a no-run mode never prints an empty report.
void cc_vm_profile_print(VirtualMachine *vm, FILE *f, bool include_run) {
    if (!vm || !f || !vm->vm_profile_enabled)
        return;

    const VmProfileCounts *ct = vm->vm_profile_comptime;
    if (ct && (ct->total > 0 || !include_run)) {
        fprintf(f, "\nVM comptime opcode profile\n");
        fprintf(f, "total_opcodes: %llu\n", (unsigned long long)ct->total);
        print_profile_counts(f, ct);
    }
    if (!include_run)
        return;

    fprintf(f, "\nVM opcode profile\n");
    fprintf(f, "total_opcodes: %llu\n",
            (unsigned long long)vm->vm_profile_run->total);
    print_profile_counts(f, vm->vm_profile_run);
}

static void json_escape(FILE *f, const char *s) {
    for (; s && *s; s++) {
        unsigned char c = (unsigned char)*s;
        switch (c) {
            case '\\':
                fputs("\\\\", f);
                break;
            case '"':
                fputs("\\\"", f);
                break;
            case '\n':
                fputs("\\n", f);
                break;
            case '\r':
                fputs("\\r", f);
                break;
            case '\t':
                fputs("\\t", f);
                break;
            default:
                if (c < 0x20)
                    fprintf(f, "\\u%04x", c);
                else
                    fputc(c, f);
                break;
        }
    }
}

// Writes "total_opcodes" through "trigrams" as members of an already-open
// JSON object, each line prefixed with `ind`; no trailing comma.
static void write_profile_counts_json(FILE *f, const VmProfileCounts *p,
                                      const char *ind) {
    fprintf(f, "%s\"total_opcodes\": %llu,\n", ind,
            (unsigned long long)p->total);
    fprintf(f, "%s\"opcodes\": [", ind);
    bool first = true;
    for (int op = 0; op < OP_COUNT; op++) {
        uint64_t count = p->counts[op];
        if (count == 0)
            continue;
        const char *name = cc_opcode_name(op);
        double pct = p->total ? (double)count * 100.0 / (double)p->total : 0.0;
        fprintf(f, "%s\n%s  {\"opcode\": \"", first ? "" : ",", ind);
        json_escape(f, name ? name : "UNKNOWN");
        fprintf(f, "\", \"count\": %llu, \"percent\": %.6f}",
                (unsigned long long)count, pct);
        first = false;
    }
    fprintf(f, "%s%s],\n", first ? "" : "\n", first ? "" : ind);

    fprintf(f, "%s\"total_bigrams\": %llu,\n", ind,
            (unsigned long long)p->bigram_total);
    fprintf(f, "%s\"bigrams\": [", ind);
    first = true;
    for (int prev = 0; prev < OP_COUNT; prev++) {
        for (int cur = 0; cur < OP_COUNT; cur++) {
            uint64_t count = p->bigram_counts[prev * OP_COUNT + cur];
            if (count == 0)
                continue;
            const char *pn = cc_opcode_name(prev);
            const char *cn = cc_opcode_name(cur);
            double bpct = p->bigram_total
                              ? (double)count * 100.0 / (double)p->bigram_total
                              : 0.0;
            fprintf(f, "%s\n%s  {\"from\": \"", first ? "" : ",", ind);
            json_escape(f, pn ? pn : "UNKNOWN");
            fprintf(f, "\", \"to\": \"");
            json_escape(f, cn ? cn : "UNKNOWN");
            fprintf(f, "\", \"count\": %llu, \"percent\": %.6f}",
                    (unsigned long long)count, bpct);
            first = false;
        }
    }
    fprintf(f, "%s%s]", first ? "" : "\n", first ? "" : ind);

    if (!p->trigram_counts || p->trigram_total == 0)
        return;

    typedef struct {
        int      a, b, c;
        uint64_t count;
    } TG;
    enum { TOP_TRIGRAMS = 25 };
    TG top[TOP_TRIGRAMS] = {0};
    for (int a = 0; a < OP_COUNT; a++) {
        for (int b = 0; b < OP_COUNT; b++) {
            for (int c = 0; c < OP_COUNT; c++) {
                uint64_t cnt =
                    p->trigram_counts[((size_t)a * OP_COUNT + b) * OP_COUNT +
                                      c];
                if (cnt == 0)
                    continue;
                int min_idx = 0;
                for (int k = 1; k < TOP_TRIGRAMS; k++)
                    if (top[k].count < top[min_idx].count)
                        min_idx = k;
                if (cnt > top[min_idx].count)
                    top[min_idx] = (TG){a, b, c, cnt};
            }
        }
    }
    for (int i = 0; i < TOP_TRIGRAMS - 1; i++)
        for (int j = i + 1; j < TOP_TRIGRAMS; j++)
            if (top[j].count > top[i].count) {
                TG tmp = top[i];
                top[i] = top[j];
                top[j] = tmp;
            }

    fprintf(f, ",\n%s\"total_trigrams\": %llu,\n", ind,
            (unsigned long long)p->trigram_total);
    fprintf(f, "%s\"trigrams\": [", ind);
    first = true;
    for (int i = 0; i < TOP_TRIGRAMS && top[i].count; i++) {
        const char *an = cc_opcode_name(top[i].a);
        const char *bn = cc_opcode_name(top[i].b);
        const char *cn = cc_opcode_name(top[i].c);
        double tpct = (double)top[i].count * 100.0 / (double)p->trigram_total;
        fprintf(f, "%s\n%s  {\"a\": \"", first ? "" : ",", ind);
        json_escape(f, an ? an : "UNKNOWN");
        fprintf(f, "\", \"b\": \"");
        json_escape(f, bn ? bn : "UNKNOWN");
        fprintf(f, "\", \"c\": \"");
        json_escape(f, cn ? cn : "UNKNOWN");
        fprintf(f, "\", \"count\": %llu, \"percent\": %.6f}",
                (unsigned long long)top[i].count, tpct);
        first = false;
    }
    fprintf(f, "\n%s]", ind);
}

// The run profile is written at the top level (when include_run) and the
// comptime profile as a nested "comptime" object.
int cc_vm_profile_write_json(VirtualMachine *vm, FILE *f, const char *mode,
                             const char *input_name, bool include_run) {
    if (!vm || !f)
        return -1;

    fprintf(f, "{\n");
    fprintf(f, "  \"tool\": \"cccc-vm-profile\",\n");
    fprintf(f, "  \"version\": \"1\",\n");
    fprintf(f, "  \"mode\": \"");
    json_escape(f, mode ? mode : "unknown");
    fprintf(f, "\",\n");
    fprintf(f, "  \"input\": \"");
    json_escape(f, input_name ? input_name : "");
    fprintf(f, "\"");
    if (include_run) {
        fprintf(f, ",\n");
        write_profile_counts_json(f, vm->vm_profile_run, "  ");
    }
    if (vm->vm_profile_comptime) {
        fprintf(f, ",\n  \"comptime\": {\n");
        write_profile_counts_json(f, vm->vm_profile_comptime, "    ");
        fprintf(f, "\n  }");
    }
    fprintf(f, "\n}\n");
    return ferror(f) ? -1 : 0;
}

/* Whether a fatal VM error should drop into the interactive debugger instead
 * of returning to the caller. Active whenever the debugger is
 * enabled (explicit -g, or auto-enabled for an interactive TTY session) and
 * the user hasn't opted out via --no-debug-on-crash. */
static inline bool vm_crash_trap_active(VirtualMachine *vm) {
    return (vm->flags & CCCC_ENABLE_DEBUGGER) &&
           !(vm->flags & CCCC_NO_DEBUG_ON_CRASH);
}

// record that an opcode handler aborted execution with a fatal
// safety violation, so a caller like --testing (src/cccc/testing.c) can tell a
// genuine trap apart from a guest function that legitimately returns -1
// through REG_A0 -- vm_eval's own return value can't distinguish the two.
static inline void cccc_vm_note_fault(VirtualMachine *vm, const char *op_name) {
    vm->runtime_fault    = true;
    vm->runtime_fault_op = op_name;
    vm->runtime_fault_pc = vm->pc;
}

// A fault was just noted. With the debugger attached to crashes, stop in it and
// let the run go on (the user may have fixed the state); otherwise the caller
// ends the run. Out of line: the dispatch loop has hundreds of trap sites, and
// each one inlined makes its register allocation worse.
static __attribute__((noinline, cold)) bool vm_fault_trap(VirtualMachine *vm) {
    if (!vm_crash_trap_active(vm))
        return false;
    cc_debug_stop(vm, &(DbgStop){.reason = DBG_STOP_FAULT,
                                 .what   = vm->runtime_fault_op});
    vm->runtime_fault = false;
    return true;
}

static void report_text(VirtualMachine *vm, FILE *to, const char *fmt,
                        va_list ap) {
    if (!vm->keeps_fault_text) {
        vfprintf(to, fmt, ap);
        return;
    }
    va_list measure;
    va_copy(measure, ap);
    int len = vsnprintf(NULL, 0, fmt, measure);
    va_end(measure);
    if (len < 0)
        return;
    char *text = realloc(vm->fault_text, vm->fault_text_len + (size_t)len + 1);
    if (!text)
        return;
    vsnprintf(text + vm->fault_text_len, (size_t)len + 1, fmt, ap);
    vm->fault_text      = text;
    vm->fault_text_len += (size_t)len;
}

void cc_report(VirtualMachine *vm, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    report_text(vm, stdout, fmt, ap);
    va_end(ap);
}

void cc_report_err(VirtualMachine *vm, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    report_text(vm, stderr, fmt, ap);
    va_end(ap);
}

static void clear_fault_text(VirtualMachine *vm) {
    free(vm->fault_text);
    vm->fault_text     = NULL;
    vm->fault_text_len = 0;
}

CcOuterFault cccc_outer_fault_save(VirtualMachine *vm) {
    return (CcOuterFault){vm->runtime_fault, vm->runtime_fault_op,
                          vm->runtime_fault_pc, vm->dbg.host_fault_signal};
}

void cccc_outer_fault_restore(VirtualMachine *vm, CcOuterFault f) {
    vm->runtime_fault         = f.fault;
    vm->runtime_fault_op      = f.op;
    vm->runtime_fault_pc      = f.pc;
    vm->dbg.host_fault_signal = f.signal;
    clear_fault_text(vm);
}

const char *cc_fault_message(VirtualMachine *vm) {
    return vm && vm->fault_text ? vm->fault_text : "";
}

int cc_safety_exec_ops(VirtualMachine *vm, int op);

int cccc_vm_eval_dispatch(VirtualMachine *vm, volatile Pc *current_pc) {
    static void *op_table[] = {
#define X(NAME, OPERANDS)  [NAME] = &&op_##NAME,
#define XS(NAME, OPERANDS) [NAME] = &&op_safety,
        OPS_X
#undef XS
#undef X
    };

    // The last instruction to run here with a watchpoint set, if any.
    Pc ran = CCCC_INVALID_PC;

dispatch:
    // An instruction with an unused result writes it here. One reset costs less
    // than a check in each handler: clang slows this loop down once a field of
    // `vm` has more than 100 uses in it.
    vm->regs[REG_ZERO] = 0;
    if (__builtin_expect(vm->dbg.host_fault_signal != 0, 0))
        return CCCC_HOST_SIGNAL_RC;
    vm->cycle++;
    if (current_pc)
        *current_pc = vm->pc;

/* Trap into the debugger REPL on a fatal error and retry (the user may
 * inspect/fix state and 'continue'); otherwise propagate the error as
 * before. Defined inside vm_eval so it can `goto dispatch`. */
#define VM_TRAP_OR_RETURN(rc)                                                  \
    do {                                                                       \
        if (vm_fault_trap(vm))                                                 \
            goto dispatch;                                                     \
        return (rc);                                                           \
    } while (0)

    /* End the frames of signal handlers that have returned. */
    if (__builtin_expect(vm->sig_depth != 0, 0))
        cccc_signal_poll_handler_returns(vm);

    /* Poll pending signals (fast path: branch predicted not-taken) */
    if (__builtin_expect(
            __atomic_load_n(&_cccc_any_pending, __ATOMIC_RELAXED) != 0, 0)) {
        // Ordered before the checks: a request made during them raises it again.
        __atomic_exchange_n(&_cccc_any_pending, 0, __ATOMIC_SEQ_CST);
        bool _still_pending = false;
        /* a handler asked this thread to unwind; here no host code is
           mid-way through. Another thread's request stays raised. */
        if (__builtin_expect(
                __atomic_load_n(&_cccc_unwind_pending, __ATOMIC_RELAXED) != 0,
                0)) {
            void (*_jump)(void) = cccc_unwind_take();
            if (_jump)
                _jump();
            _still_pending = true;
        }
        /* A comptime thread failed: the comptime code of its run stops. */
        if (__builtin_expect(vm->comptime_failed_level != 0, 0)) {
            if (vm->comptime_depth >= vm->comptime_failed_level) {
                vm->pc = CCCC_INVALID_PC;
                return 0;
            }
            _still_pending = true;
        }
        /* a thread of an abandoned test ends here. While one is being
           reaped every other thread keeps the request alive, in case the
           thread it is aimed at runs next. */
        if (__builtin_expect(
                __atomic_load_n(&vm->abandon_epoch, __ATOMIC_RELAXED) != 0,
                0)) {
            if (cccc_thrd_should_abandon(vm)) {
                cccc_thread_exit_begin();
                vm->regs[REG_A0] = 0;
                vm->pc           = CCCC_INVALID_PC;
                return 0;
            }
            _still_pending = true;
        }
        if (__builtin_expect(
                __atomic_load_n(&vm->exit_stops_main, __ATOMIC_RELAXED), 0)) {
            if (cccc_thrd_is_main()) {
                __atomic_store_n(&vm->exit_stops_main, 0, __ATOMIC_RELAXED);
                cccc_thread_exit_begin();
                vm->pc = CCCC_INVALID_PC;
                return 0;
            }
            _still_pending = true;
        }
        switch (cccc_interrupt_poll(vm)) {
        case CC_INTERRUPT_NONE:
            break;
        case CC_INTERRUPT_WAITING:
            _still_pending = true;
            break;
        case CC_INTERRUPT_ENDS:
            vm->pc = CCCC_INVALID_PC;
            return 0;
        }
        if (__builtin_expect(
                __atomic_load_n(&vm->teardown_stop, __ATOMIC_RELAXED), 0)) {
            cccc_thrd_stop_for_teardown(vm);
            _still_pending = true;
        }
        if (__builtin_expect(cc_safe_point_pending != 0, 0)) {
            cc_safe_point_pending = 0;
            if (vm->debug_hooks && vm->debug_hooks->safe_point)
                vm->debug_hooks->safe_point(vm);
        }
        for (int _sig = 1; _sig < CCCC_NSIG; _sig++) {
            if (!_cccc_pending[_sig])
                continue;
            /* A blocked signal stays pending until it is unblocked. */
            if (vm->sig_blocked & (1u << (unsigned)(_sig - 1))) {
                _still_pending = true;
                continue;
            }
            SigSlot *_slot = &vm->vm_sigslots[_sig];
            /* The handler needs a frame for its register snapshot; with none
               free the signal stays pending. */
            if (_slot->action == 2 && !cccc_signal_can_nest(vm)) {
                _still_pending = true;
                continue;
            }
            _cccc_pending[_sig] = 0;
            if (_slot->action == 1)
                continue; /* IGN */
            if (_slot->action == 2) {
                /* VM handler: push return address and jump to handler */
                Pc _target = cc_guest_fn_entry(vm, _slot->handler_fn);
                if (_target == CCCC_INVALID_PC || _target > vm->text_ptr) {
                    cc_report_err(vm,
                                  "error: invalid signal handler for sig %d\n",
                                  _sig);
                    VM_TRAP_OR_RETURN(-1);
                }
                if (check_stack_overflow(vm, 1))
                    VM_TRAP_OR_RETURN(-1);
                *--vm->sp = (long long)vm->pc;
                /* Snapshot the registers before REG_A0 takes the signal
                   number, so the handler's return restores the interrupted
                   value. */
                cccc_signal_enter_handler(vm, _sig, /*async=*/true);
                vm->regs[REG_A0] = (long long)_sig;
                vm->pc           = _target;
                /* Other signals may still be pending behind this one --
                   don't let clearing _cccc_any_pending above cause them to
                   be missed until some unrelated event re-sets it. */
                for (int _k = 1; _k < CCCC_NSIG; _k++) {
                    if (_cccc_pending[_k]) {
                        __atomic_store_n(&_cccc_any_pending, 1, __ATOMIC_RELAXED);
                        break;
                    }
                }
                goto dispatch; /* resume at handler; delivers one signal per
                                  re-entry */
            }
            /* DFL: delegate to host */
            raise(_sig);
        }
        if (_still_pending)
            __atomic_store_n(&_cccc_any_pending, 1, __ATOMIC_RELAXED);
    }

    if ((vm->flags & CCCC_BUILT_FLAGS & CCCC_ENABLE_DEBUGGER) &&
        (vm->dbg.pending_op || vm->dbg.step.kind || vm->dbg.num_breakpoints ||
         vm->dbg.num_watchpoints)) {
        // A frame operation scheduled by an earlier REPL: an instruction
        // that entered it (BTRAP) has finished by now.
        if (vm->dbg.pending_op) {
            cc_apply_frame_op(vm);
            goto dispatch;
        }
        bool watched =
            vm->dbg.num_watchpoints && cc_debug_check_watchpoints(vm, ran);
        // A step set at the stops below runs an instruction first.
        DbgStepKind step    = vm->dbg.step.kind;
        bool        stepped = step && cc_debug_step_done(vm);
        int  bp_hit  = vm->dbg.num_breakpoints ? cc_debug_check_breakpoint(vm)
                                               : -1;
        if (watched) {
            cc_debug_stop(vm, &(DbgStop){.reason = DBG_STOP_WATCH,
                                         .index  = bp_hit,
                                         .pc     = ran == CCCC_INVALID_PC
                                                       ? vm->dbg.ran_pc
                                                       : ran});
            if (vm->dbg.pending_op)
                goto dispatch;
        } else if (bp_hit >= 0) {
            cc_debug_stop(vm, &(DbgStop){.reason = DBG_STOP_BREAKPOINT,
                                         .index  = bp_hit});
            if (vm->dbg.pending_op)
                goto dispatch;
        } else if (stepped) {
            cc_debug_stop(vm, &(DbgStop){.reason = step == DBG_STEP_ENTRY
                                                       ? DBG_STOP_ENTRY
                                                       : DBG_STOP_STEP});
            if (vm->dbg.pending_op)
                goto dispatch;
        }
        if (vm->dbg.num_watchpoints)
            ran = vm->dbg.ran_pc = vm->pc;
    }

    {
        if (__builtin_expect(vm->pc == CCCC_INVALID_PC, 0))
            return (int)vm->regs[REG_A0];
        int op = (int)cc_read_word(vm);
        if (__builtin_expect(
                op < 0 || op >= (int)(sizeof(op_table) / sizeof(op_table[0])) ||
                    !op_table[op],
                0)) {
            cc_report(vm, "unknown instruction:%d\n", op);
            cccc_vm_note_fault(vm, "<unknown>");
            VM_TRAP_OR_RETURN(-1);
        }
        if (__builtin_expect(vm->vm_profile_enabled, 0)) {
            VmProfileCounts *p = vm->vm_profile_in_comptime
                                     ? vm->vm_profile_comptime
                                     : vm->vm_profile_run;
            p->counts[op]++;
            p->total++;
            if (p->bigram_started) {
                int prev = p->prev_op;
                p->bigram_counts[prev * OP_COUNT + op]++;
                p->bigram_total++;
                if (p->trigram_counts) {
                    if (p->trigram_started) {
                        p->trigram_counts[((size_t)p->prev2_op * OP_COUNT +
                                           prev) *
                                              OP_COUNT +
                                          op]++;
                        p->trigram_total++;
                    }
                    p->prev2_op        = prev;
                    p->trigram_started = true;
                }
            } else {
                p->bigram_started = true;
            }
            p->prev_op = op;
        }
        if (vm->debug_vm) {
            const char *name = cc_opcode_name(op);
            if (name)
                printf("%lld> %s\n", vm->cycle, name);
            else
                printf("%lld> OP_%d\n", vm->cycle, op);
        }
        goto *op_table[op];
    }

#define X(NAME, OPERANDS)                                                      \
    op_##NAME : {                                                              \
        int _r = op_##NAME##_fn(vm);                                           \
        if (__builtin_expect(_r != 0, 0)) {                                    \
            cccc_vm_note_fault(vm, #NAME);                                     \
            VM_TRAP_OR_RETURN(_r);                                             \
        }                                                                      \
        if (__builtin_expect(vm->pc == CCCC_INVALID_PC, 0))                    \
            return (int)vm->regs[REG_A0];                                      \
        goto dispatch;                                                         \
    }
#define XS(NAME, OPERANDS)
    OPS_X
#undef XS
#undef X

    // The stack-safety opcodes (XS) share this one label: the -0 loop never
    // sees their handlers, and each costs it nothing.
op_safety : {
        int _op = (int)vm->text_seg[vm->pc - 1];
        int _r  = cc_safety_exec_ops(vm, _op);
        if (__builtin_expect(_r != 0, 0)) {
            cccc_vm_note_fault(vm, cc_opcode_name(_op));
            VM_TRAP_OR_RETURN(_r);
        }
        if (__builtin_expect(vm->pc == CCCC_INVALID_PC, 0))
            return (int)vm->regs[REG_A0];
        goto dispatch;
    }

#undef VM_TRAP_OR_RETURN
    return -1;
}

// ========== Segment reserve-and-commit helpers ==========

void vm_alloc_segments(VirtualMachine *vm) {
    size_t initial_text   = (size_t)vm->poolsize * sizeof(InstrWord);
    size_t initial_data   = (size_t)vm->poolsize;
    size_t initial_stack  = (size_t)vm->poolsize * sizeof(long long);

    size_t reserved_text  = (size_t)vm->poolsize_max * sizeof(InstrWord);
    size_t reserved_data  = (size_t)vm->poolsize_max;
    size_t reserved_stack = (size_t)vm->poolsize_max * sizeof(long long);
    size_t reserved_heap  = (size_t)vm->poolsize_max;

    // Reserve virtual ranges (base pointers will never move)
    vm->text_seg  = (InstrWord *)cccc_vm_reserve(reserved_text);
    vm->data_seg  = (char *)cccc_vm_reserve(reserved_data);
    vm->stack_seg = (long long *)cccc_vm_reserve(reserved_stack);
    vm->heap_seg  = (char *)cccc_vm_reserve(reserved_heap);
    if (!vm->text_seg || !vm->data_seg || !vm->stack_seg || !vm->heap_seg)
        error("could not reserve VM memory segments");

    // Stack grows downward: commit the TOP initial_stack bytes so that
    // sp/bp start at the top of the reservation and stack_base sits at
    // the bottom of the initially-committed slice.
    size_t stack_top_off = reserved_stack - initial_stack;

    if (cccc_vm_commit(vm->text_seg, 0, initial_text) != 0 ||
        cccc_vm_commit(vm->data_seg, 0, initial_data) != 0 ||
        cccc_vm_commit(vm->stack_seg, stack_top_off, initial_stack) != 0 ||
        cccc_vm_commit(vm->heap_seg, 0, reserved_heap) != 0)
        error("could not commit VM memory segments");

    vm->text_committed  = initial_text;
    vm->data_committed  = initial_data;
    vm->stack_committed = initial_stack;
    vm->heap_committed  = reserved_heap;

    // Derived pointers
    vm->old_text_seg = vm->text_seg;
    vm->text_ptr     = 0;
    vm->data_ptr     = vm->data_seg;
    vm->heap_end     = vm->heap_seg + vm->heap_committed;
    vm->heap_alloc   = heap_alloc_create(vm->heap_seg, vm->heap_committed);
    if (!vm->heap_alloc)
        error("could not create the VM heap allocator");

    // Stack: sp/bp at top of reservation; stack_base = bottom of committed
    // region
    vm->sp         = (long long *)((char *)vm->stack_seg + reserved_stack);
    vm->bp         = vm->sp;
    vm->stack_base = (long long *)((char *)vm->stack_seg + stack_top_off);
    vm->initial_sp = vm->sp;
    vm->initial_bp = vm->bp;

    cc_emit_intrinsic_stubs(vm);
}

void cccc_exec_state_save(VirtualMachine *vm, ExecState *state) {
    memcpy(state->regs, vm->regs, sizeof(state->regs));
    memcpy(state->fregs, vm->fregs, sizeof(state->fregs));
    state->pc              = vm->pc;
    state->bp              = vm->bp;
    state->sp              = vm->sp;
    state->cycle           = vm->cycle;
    state->initial_sp      = vm->initial_sp;
    state->initial_bp      = vm->initial_bp;
    state->stack_seg       = vm->stack_seg;
    state->stack_base      = vm->stack_base;
    state->stack_committed = vm->stack_committed;
    state->heap_marks      = vm->heap_marks;
    state->frame_allocs    = vm->frame_allocs;
    state->frame_epoch_counter = vm->frame_epoch_counter;
    state->frame_epochs        = vm->frame_epochs;
    state->saved_links         = vm->saved_links;
    state->live_epochs         = vm->live_epochs;
    state->stack_intervals     = vm->stack_intervals;
    state->comptime_frames = vm->comptime_frames;
    state->frame_records   = vm->dbg.frame_records;
    state->comptime_depth  = vm->comptime_depth;
    state->error_jmp_buf   = vm->error_jmp_buf;
    state->sig_blocked     = vm->sig_blocked;
    state->sig_depth       = vm->sig_depth;
    state->sig_frames      = vm->sig_frames;
}

void cccc_exec_state_restore(VirtualMachine *vm, const ExecState *state) {
    memcpy(vm->regs, state->regs, sizeof(state->regs));
    memcpy(vm->fregs, state->fregs, sizeof(state->fregs));
    vm->pc              = state->pc;
    vm->bp              = state->bp;
    vm->sp              = state->sp;
    vm->cycle           = state->cycle;
    vm->initial_sp      = state->initial_sp;
    vm->initial_bp      = state->initial_bp;
    vm->stack_seg       = state->stack_seg;
    vm->stack_base      = state->stack_base;
    vm->stack_committed = state->stack_committed;
    vm->heap_marks      = state->heap_marks;
    vm->frame_allocs    = state->frame_allocs;
    vm->frame_epoch_counter = state->frame_epoch_counter;
    vm->frame_epochs        = state->frame_epochs;
    vm->saved_links         = state->saved_links;
    vm->live_epochs         = state->live_epochs;
    vm->stack_intervals     = state->stack_intervals;
    vm->comptime_frames = state->comptime_frames;
    vm->dbg.frame_records = state->frame_records;
    // Read without the GIL by a library thread calling back.
    __atomic_store_n(&vm->comptime_depth, state->comptime_depth,
                     __ATOMIC_RELAXED);
    vm->error_jmp_buf     = state->error_jmp_buf;
    vm->sig_blocked       = state->sig_blocked;
    vm->sig_depth         = state->sig_depth;
    vm->sig_frames        = state->sig_frames;
}

int cccc_exec_state_alloc_stack(VirtualMachine *vm, ExecState *state) {
    memset(state, 0, sizeof(*state));

    size_t initial_stack  = (size_t)vm->poolsize * sizeof(long long);
    size_t reserved_stack = (size_t)vm->poolsize_max * sizeof(long long);
    size_t stack_top_off  = reserved_stack - initial_stack;

    state->stack_seg      = (long long *)cccc_vm_reserve(reserved_stack);
    if (!state->stack_seg)
        return -1;
    if (cccc_vm_commit(state->stack_seg, stack_top_off, initial_stack) != 0) {
        cccc_vm_release(state->stack_seg, reserved_stack);
        memset(state, 0, sizeof(*state));
        return -1;
    }

    state->stack_committed = initial_stack;
    state->sp = (long long *)((char *)state->stack_seg + reserved_stack);
    state->bp = state->sp;
    state->stack_base = (long long *)((char *)state->stack_seg + stack_top_off);
    state->initial_sp = state->sp;
    state->initial_bp = state->bp;

    return 0;
}

void cccc_exec_state_release_stack(VirtualMachine *vm, ExecState *state) {
    if (!state)
        return;
    size_t reserved_stack = (size_t)vm->poolsize_max * sizeof(long long);
    if (state->stack_seg) {
        // The next thread's stack may be mapped where this one was.
        if (vm->dbg.step.stack == state->stack_seg)
            vm->dbg.step.kind = DBG_STEP_NONE;
        cc_race_forget(vm, state->stack_seg, reserved_stack);
        cccc_vm_release(state->stack_seg, reserved_stack);
    }
    cccc_signal_frames_free(vm, state->sig_frames);
    state->sig_frames = NULL;
    free(state->heap_marks.bps);
    free(state->heap_marks.depths);
    free(state->heap_marks.marks);
    state->heap_marks = (HeapMarks){0};
    hashmap_deinit(&state->live_epochs);
    free(state->frame_epochs.bps);
    free(state->frame_epochs.epochs);
    free(state->frame_epochs.depths);
    free(state->stack_intervals.iv);
    free(state->saved_links.at);
    state->saved_links     = (SavedLinks){0};
    state->frame_epochs    = (FrameEpochs){0};
    state->stack_intervals = (StackIntervals){0};
    for (int i = 0; i < state->frame_allocs.count; i++)
        cc_safety_release_frame(vm, state->frame_allocs.ptrs[i]);
    free(state->frame_allocs.ptrs);
    state->frame_allocs = (FrameAllocs){0};
    free(state->comptime_frames.v);
    state->comptime_frames = (ComptimeFrames){0};
    free(state->frame_records.v);
    state->frame_records = (FrameRecords){0};
    state->stack_seg  = NULL;
}

void cccc_heap_marks_unwind_thread(VirtualMachine *vm) {
    heap_marks_truncate_to(vm, vm->initial_bp);
}

void cccc_exec_state_prepare_call(VirtualMachine *vm, ExecState *state,
                                  Pc entry, long long arg) {
    size_t reserved_stack = (size_t)vm->poolsize_max * sizeof(long long);
    size_t initial_stack  = (size_t)vm->poolsize * sizeof(long long);

    memset(state->regs, 0, sizeof(state->regs));
    memset(state->fregs, 0, sizeof(state->fregs));
    state->pc    = entry;
    state->cycle = 0;
    state->sp    = (long long *)((char *)state->stack_seg + reserved_stack);
    state->bp    = state->sp;
    state->stack_base = (long long *)((char *)state->stack_seg +
                                      reserved_stack - initial_stack);
    state->initial_sp = state->sp;
    state->initial_bp = state->bp;
    state->regs[REG_A0] = arg;
    *--state->sp        = 0;
}

int vm_text_ensure_count(VirtualMachine *vm, Pc num_words) {
    size_t needed_bytes = (size_t)num_words * sizeof(InstrWord);
    if (needed_bytes <= vm->text_committed)
        return 0;
    size_t reserved = (size_t)vm->poolsize_max * sizeof(InstrWord);
    if (needed_bytes > reserved)
        return -1;
    // Round up to next poolsize-element chunk
    size_t chunk         = (size_t)vm->poolsize * sizeof(InstrWord);
    size_t new_committed = ((needed_bytes + chunk - 1) / chunk) * chunk;
    if (new_committed > reserved)
        new_committed = reserved;
    if (cccc_vm_commit(vm->text_seg, vm->text_committed,
                       new_committed - vm->text_committed) != 0)
        return -1;
    vm->text_committed = new_committed;
    return 0;
}

int vm_data_ensure(VirtualMachine *vm, long long needed) {
    long long current_used = vm->data_ptr - vm->data_seg;
    long long committed    = (long long)vm->data_committed;
    if (current_used + needed <= committed)
        return 0;
    long long want     = current_used + needed;
    long long reserved = (long long)vm->poolsize_max -
                         (long long)vm->unsized_slots * CCCC_UNSIZED_SLOT;
    if (want > reserved)
        return -1;
    long long chunk         = (long long)vm->poolsize;
    long long new_committed = ((want + chunk - 1) / chunk) * chunk;
    if (new_committed > reserved)
        new_committed = reserved;
    if (cccc_vm_commit(vm->data_seg, (size_t)committed,
                       (size_t)(new_committed - committed)) != 0)
        return -1;
    vm->data_committed = (size_t)new_committed;
    return 0;
}

size_t cc_data_left(const VirtualMachine *vm, const void *p) {
    const char *at = p;
    if (!vm->data_seg || at < vm->data_seg)
        return 0;
    if (at < vm->data_ptr)
        return (size_t)(vm->data_ptr - at);
    const char *top = vm->data_seg + vm->poolsize_max;
    if (at >= top ||
        at < top - (long long)vm->unsized_slots * CCCC_UNSIZED_SLOT)
        return 0;
    return (size_t)((top - at - 1) % CCCC_UNSIZED_SLOT) + 1;
}

// Brings `*seg` up to `size` bytes of `tmpl`; false when there was nothing new.
static bool tls_sync(VirtualMachine *vm, char **seg, size_t *live,
                     const char *tmpl, size_t size) {
    if (size <= *live)
        return false;
    // Page-aligned, which covers CCCC_MAX_DATA_ALIGN.
    if (!*seg && !(*seg = cccc_vm_reserve((size_t)vm->poolsize_max)))
        error("failed to reserve the thread-local segment");
    if (size > (size_t)vm->poolsize_max ||
        cccc_vm_commit(*seg, *live, size - *live) != 0)
        error("thread-local storage overflow (limit: %d bytes)",
              vm->poolsize_max);
    memcpy(*seg + *live, tmpl + *live, size - *live);
    *live = size;
    return true;
}

void cc_tls_sync(VirtualMachine *vm) {
    if (!tls_sync(vm, &vm->main_tls_seg, &vm->tls_live_size, vm->tls_template,
                  vm->tls_template_size))
        return;
    vm->current_tls_seg  = vm->main_tls_seg;
    vm->current_tls_size = vm->tls_live_size;
}

// Gives main's thread-locals their initial values, for a new program run.
static void tls_reset(VirtualMachine *vm) {
    vm->tls_live_size = 0;
    cc_tls_sync(vm);
}

void cc_storage_rollback(VirtualMachine *vm, size_t tls_size, int slots) {
    if (vm->tls_live_size > tls_size) {
        memset(vm->main_tls_seg + tls_size, 0, vm->tls_live_size - tls_size);
        vm->tls_live_size = tls_size;
    }
    if (vm->tls_template_size > tls_size) {
        memset(vm->tls_template + tls_size, 0,
               vm->tls_template_size - tls_size);
        vm->tls_template_size = tls_size;
    }
    for (; vm->unsized_slots > slots; vm->unsized_slots--)
        memset(vm->data_seg + vm->poolsize_max -
                   (long long)vm->unsized_slots * CCCC_UNSIZED_SLOT,
               0, CCCC_UNSIZED_SLOT);
}

int vm_stack_grow(VirtualMachine *vm, int slots_needed) {
    char  *seg_start    = (char *)vm->stack_seg;
    char  *current_base = (char *)vm->stack_base;
    size_t need_bytes   = (size_t)slots_needed * sizeof(long long);
    size_t chunk        = (size_t)vm->poolsize * sizeof(long long);

    // Ensure chunk is large enough for the immediate need
    if (chunk < need_bytes)
        chunk = ((need_bytes + (size_t)vm->poolsize * sizeof(long long) - 1) /
                 ((size_t)vm->poolsize * sizeof(long long))) *
                ((size_t)vm->poolsize * sizeof(long long));

    // Clamp to reservation floor
    if (current_base - chunk < seg_start) {
        chunk = (size_t)(current_base - seg_start);
        if (chunk < need_bytes)
            return -1; // True overflow — reservation exhausted
    }

    char  *new_base = current_base - chunk;
    size_t off      = (size_t)(new_base - seg_start);

    if (cccc_vm_commit(seg_start, off, chunk) != 0)
        return -1;

    vm->stack_base       = (long long *)new_base;
    vm->stack_committed += chunk;
    return 0;
}

// ========== End segment helpers ==========

static bool is_leak(const HeapBlockInfo *b) {
    return b->kind == ALLOC_KIND_USER && !b->freed && !b->comptime;
}

static void leak_count(const HeapBlockInfo *b, void *n) {
    if (is_leak(b))
        ++*(int *)n;
}

static void leak_print(const HeapBlockInfo *b, void *unused) {
    (void)unused;
    if (is_leak(b))
        printf("  0x%llx  %zu bytes  (alloc PC: %lld)\n", (long long)b->base,
               b->requested, b->pc);
}

// Lists every block the program left live, before the heap is released.
static void report_leaks(VirtualMachine *vm) {
    int count = 0;
    heap_alloc_each(vm->heap_alloc, leak_count, &count);
    if (!count)
        return;
    printf("\n========== MEMORY LEAK DETECTED ==========\n");
    printf("%d allocation(s) not freed:\n", count);
    heap_alloc_each(vm->heap_alloc, leak_print, NULL);
    printf("==========================================\n");
}

void cc_init(VirtualMachine *vm, uint32_t flags) {
    // Zero-initialize the VM struct
    memset(vm, 0, sizeof(VirtualMachine));

    // Set runtime flags
    vm->flags = flags & CCCC_BUILT_FLAGS;

    vm->compiler.parse_site = cc_parse_site_default;
    vm->comptime_hooks      = cc_comptime_hooks_default;
    vm->debug_hooks         = cc_debug_hooks_default;
    vm->include_resolver    = cc_include_resolver_default;

    // restart/return need ENT3 frame snapshots, so they exist only when the
    // debugger was asked for (main() clears this for crash-only debugging).
    vm->dbg.frame_records_on = (flags & CCCC_ENABLE_DEBUGGER) != 0;

    // Set defaults
    vm->poolsize = 256 * 1024; // 256K elements initial commit
    vm->poolsize_max =
        256 * 256 * 1024;      // 64M elements reserved (address space only)
    vm->debug_vm = 0;

    // Set #embed directive defaults
    vm->compiler.embed_limit      = 10 * 1024 * 1024; // 10MB soft warning limit
    vm->compiler.embed_hard_limit = 50 * 1024 * 1024; // 50MB secondary warning
    vm->compiler.embed_hard_error = false; // Default to warnings, not errors

    // URL fetch defaults (only consulted in curl-enabled builds; see also
    // the --url-timeout/--url-max-size overrides in main.c)
    vm->compiler.url_timeout  = 30;               // seconds
    vm->compiler.url_max_size = 10 * 1024 * 1024; // 10MB fetch cap

    // Tail-call elimination is unconditional: deep-recursion correctness
    // depends on CALLT reusing the current frame instead of growing the host
    // stack. Eligibility is still decided per call site by
    // can_emit_tail_call().
    vm->compiler.tail_calls            = true;

    vm->compiler.comptime.macro_recursion_limit = 256;
    vm->compiler.warnings              = CCCC_WARN_ON_BY_DEFAULT;
    vm->compiler.warning_errors        = CCCC_WARN_ERROR_BY_DEFAULT;
    vm->compiler.warning_no_errors     = 0;

    // Return buffer pool will be allocated in data segment during codegen
    vm->compiler.return_buffer_size  = 1024;
    vm->compiler.return_buffer_count = RETURN_BUFFER_POOL_SIZE;
    vm->compiler.return_buffer_index =
        0;        // Compile-time index (unused with RETBUF)
    vm->runtime_return_buffer_index =
        0;        // Runtime rotation index for RETBUF opcode
    for (int i = 0; i < RETURN_BUFFER_POOL_SIZE; i++) {
        vm->compiler.return_buffer_pool[i] =
            NULL; // Will be set to data segment locations
        vm->compiler.return_buffer_offsets[i] = -1;
    }

    // Initialize parser arena BEFORE init_macros to avoid orphaning blocks
    // (init_macros allocates from the arena, so arena must be initialized
    // first)
    arena_init(&vm->compiler.parser_arena, 0); // 0 = use default (1MB)

    // Initialize included_headers HashMap for header-based stdlib loading
    vm->compiler.included_headers.capacity = 0;
    vm->compiler.included_headers.buckets  = NULL;
    vm->compiler.included_headers.used     = 0;

    // Initialize include_guards HashMap for header guard tracking
    vm->compiler.include_guards.capacity = 0;
    vm->compiler.include_guards.buckets  = NULL;
    vm->compiler.include_guards.used     = 0;

    // Initialize url_to_path HashMap for URL include tracking
    vm->compiler.url_to_path.capacity = 0;
    vm->compiler.url_to_path.buckets  = NULL;
    vm->compiler.url_to_path.used     = 0;
    vm->compiler.url_cache_dir   = NULL;  // Initialized on first URL include
    vm->compiler.url_mirror_used = false;

    // Initialize include_cache HashMap
    vm->compiler.include_cache.capacity = 0;
    vm->compiler.include_cache.buckets  = NULL;
    vm->compiler.include_cache.used     = 0;

    // Initialize file_buffers StringArray
    vm->compiler.file_buffers.data     = NULL;
    vm->compiler.file_buffers.len      = 0;
    vm->compiler.file_buffers.capacity = 0;

    // Default to GNU C17 (matches modern gcc/clang defaults)
    vm->compiler.c_std           = CCCC_STD_C23;
    vm->compiler.c_std_gnu       = true;

    init_macros(vm);
    cc_init_parser(vm);

    vm->heap_marks    = (HeapMarks){0};
    vm->frame_allocs  = (FrameAllocs){0};

    vm->vla_depth     = 0;

    vm->dynlibs         = NULL;
    vm->dynlib_count    = 0;
    vm->dynlib_capacity = 0;
    vm->dynsyms         = NULL;
    vm->dynsym_count    = 0;
    vm->dynsym_capacity = 0;
    vm->dyn_next_token  = 1;
    vm->dyn_error       = NULL;

    // CCCC's own header directory, used only as an on-disk fallback for
    // standard headers (search_include_paths tries the embedded
    // src/core/std_table.c table first). Deliberately not pushed into
    // include_paths: standard headers need no search-path entry to resolve
    // (see docs/headers.md), and keeping it out means a user -I always wins,
    // and a native build never forwards CCCC's polyfill headers to the native
    // compiler.
    vm->compiler.builtin_include_dir = "./include";

    cc_define(vm, "CCCC_HAS_FFI", "1");

    // Initialize error collection fields
    vm->errors             = NULL;
    vm->errors_tail        = NULL;
    vm->error_count        = 0;
    vm->warning_count      = 0;
    vm->max_errors         = 20;    // Default max errors before stopping
    vm->collect_errors     = false; // Disabled by default (opt-in)
    vm->warnings_as_errors = false; // Disabled by default

    if (vm->flags & CCCC_ENABLE_DEBUGGER) {
        cc_debug_init(vm);
    }

    cccc_gil_init(vm);
    if (vm->comptime_hooks)
        vm->comptime_hooks->registry_init(vm);
}

#if !defined(_WIN32) && !defined(_WIN64)
// What vm->gil_mutex points at. The mutex stays first so the pointer is also
// a pthread_mutex_t *.
struct Gil {
    pthread_mutex_t mutex;
    pthread_t       owner; // valid while owned; read by any thread
    atomic_bool     owned;
    atomic_int      waiting; // threads blocked taking it
    atomic_uint     takes;   // times a thread has taken it free
    struct Gil     *next_abandoned;
};

// Abandoned GILs stay reachable, so leak checkers do not report them.
static Gil *abandoned_gils;

static bool gil_held_by_caller(const VirtualMachine *vm) {
    const Gil *gil = vm->gil_mutex;
    return gil && atomic_load(&gil->owned) &&
           pthread_equal(__atomic_load_n(&gil->owner, __ATOMIC_RELAXED),
                         pthread_self());
}
#endif

void cccc_gil_init(VirtualMachine *vm) {
    if (!vm || vm->gil_initialized)
        return;
#if !defined(_WIN32) && !defined(_WIN64)
    Gil *gil = calloc(1, sizeof(*gil));
    if (!gil)
        error("could not allocate VM GIL");
    pthread_mutex_t    *mutex = &gil->mutex;
    pthread_mutexattr_t attr;
    if (pthread_mutexattr_init(&attr) != 0)
        error("could not initialize VM GIL attributes");
    if (pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE) != 0)
        error("could not make VM GIL recursive");
    if (pthread_mutex_init(mutex, &attr) != 0)
        error("could not initialize VM GIL");
    pthread_mutexattr_destroy(&attr);
    vm->gil_mutex = gil;
#endif
    vm->gil_initialized = 1;
}

void cccc_gil_destroy(VirtualMachine *vm) {
    if (!vm || !vm->gil_initialized)
        return;
#if !defined(_WIN32) && !defined(_WIN64)
    Gil *gil = vm->gil_mutex;
    if (gil) {
        pthread_mutex_destroy(&gil->mutex);
        free(gil);
    }
#endif
    vm->gil_mutex       = NULL;
    vm->gil_initialized = 0;
}

// Threads still running may be waiting for the GIL: it stays taken, so they
// never run VM code again, and is never destroyed.
void cccc_gil_abandon(VirtualMachine *vm) {
#if !defined(_WIN32) && !defined(_WIN64)
    Gil *gil = vm->gil_mutex;
    if (gil) {
        gil->next_abandoned = __atomic_load_n(&abandoned_gils, __ATOMIC_RELAXED);
        while (!__atomic_compare_exchange_n(&abandoned_gils,
                                            &gil->next_abandoned, gil, true,
                                            __ATOMIC_RELEASE, __ATOMIC_RELAXED))
            ;
    }
#endif
    vm->gil_mutex       = NULL;
    vm->gil_initialized = 0;
    vm->gil_depth       = 0;
}

// A jump out of a signal handler that lands in a GIL hand-off leaves the mutex
// or its owner fields unusable, so it waits for the hand-off to finish. Other
// host code is protected the same way: the jump waits for the dispatch poll.
// One struct, so the pair costs one thread-local lookup.
struct CcUnwindHold {
    volatile sig_atomic_t depth;
    void (*volatile jump)(void);
};
static _Thread_local CcUnwindHold t_hold;
// Raised while some thread has a request, so a poll on another thread leaves
// the wake-up for the one it is for.
volatile sig_atomic_t _cccc_unwind_pending;

CcUnwindHold *cccc_unwind_hold_begin(void) {
    CcUnwindHold *hold = &t_hold;
    hold->depth++;
    return hold;
}

void cccc_unwind_hold_end(void) {
    cccc_unwind_hold_end_on(&t_hold);
}

void cccc_unwind_hold_end_on(CcUnwindHold *hold) {
    if (--hold->depth == 0 && hold->jump) {
        void (*jump)(void) = hold->jump;
        hold->jump         = NULL;
        __atomic_store_n(&_cccc_unwind_pending, 0, __ATOMIC_RELAXED);
        jump();
    }
}

int cccc_unwind_request(void (*jump)(void)) {
    bool overdue = t_hold.jump != NULL;
    t_hold.jump  = jump;
    __atomic_store_n(&_cccc_unwind_pending, 1, __ATOMIC_RELAXED);
    __atomic_store_n(&_cccc_any_pending, 1, __ATOMIC_RELAXED);
    if (t_hold.depth)
        return CCCC_UNWIND_HELD;
    return overdue ? CCCC_UNWIND_OVERDUE : CCCC_UNWIND_QUEUED;
}

void cccc_unwind_cancel(void) {
    t_hold.jump = NULL;
    __atomic_store_n(&_cccc_unwind_pending, 0, __ATOMIC_RELAXED);
}

void (*cccc_unwind_take(void))(void) {
    void (*jump)(void) = t_hold.jump;
    if (t_hold.depth || !jump)
        return NULL;
    t_hold.jump = NULL;
    __atomic_store_n(&_cccc_unwind_pending, 0, __ATOMIC_RELAXED);
    return jump;
}

#if !defined(_WIN32) && !defined(_WIN64)
static void gil_taken(VirtualMachine *vm, Gil *gil) {
    if (vm->gil_depth++ == 0) {
        __atomic_store_n(&gil->owner, pthread_self(), __ATOMIC_RELAXED);
        atomic_store(&gil->owned, true);
        atomic_fetch_add_explicit(&gil->takes, 1, memory_order_release);
    }
}
#endif

// The caller holds the unwind hold. `vm` may be gone until the GIL is taken,
// which an abandoned GIL never is.
unsigned cccc_gil_take_held(VirtualMachine *vm, Gil *gil) {
#if !defined(_WIN32) && !defined(_WIN64)
    atomic_fetch_add(&gil->waiting, 1);
    pthread_mutex_lock(&gil->mutex);
    atomic_fetch_sub(&gil->waiting, 1);
    gil_taken(vm, gil);
    return atomic_load_explicit(&gil->takes, memory_order_relaxed);
#else
    (void)vm;
    (void)gil;
    return 0;
#endif
}

void cccc_gil_acquire(VirtualMachine *vm) {
    if (!vm)
        return;
    if (!vm->gil_initialized)
        cccc_gil_init(vm);
    cccc_unwind_hold_begin();
    cccc_gil_take_held(vm, vm->gil_mutex);
    cccc_unwind_hold_end();
}

bool cccc_gil_try_acquire(VirtualMachine *vm) {
    if (!vm->gil_initialized)
        cccc_gil_init(vm);
#if !defined(_WIN32) && !defined(_WIN64)
    Gil *gil = vm->gil_mutex;
    cccc_unwind_hold_begin();
    bool locked = pthread_mutex_trylock(&gil->mutex) == 0;
    if (locked)
        gil_taken(vm, gil);
    cccc_unwind_hold_end();
    return locked;
#else
    return true;
#endif
}

// The caller holds the unwind hold. Returns how often the GIL had been taken;
// nothing here reads `vm` once it is free.
unsigned cccc_gil_release_held(VirtualMachine *vm) {
    if (!vm->gil_initialized)
        return 0;
#if !defined(_WIN32) && !defined(_WIN64)
    Gil     *gil   = vm->gil_mutex;
    unsigned takes = atomic_load_explicit(&gil->takes, memory_order_relaxed);
    if (--vm->gil_depth == 0)
        atomic_store(&gil->owned, false);
    pthread_mutex_unlock(&gil->mutex);
    return takes;
#else
    return 0;
#endif
}

void cccc_gil_release(VirtualMachine *vm) {
    if (!vm || !vm->gil_initialized)
        return;
    cccc_unwind_hold_begin();
    cccc_gil_release_held(vm);
    cccc_unwind_hold_end();
}

// Levels of the GIL the calling thread holds (0 when another thread owns it).
static int gil_depth_of_caller(const VirtualMachine *vm) {
#if !defined(_WIN32) && !defined(_WIN64)
    if (vm && vm->gil_initialized && gil_held_by_caller(vm))
        return vm->gil_depth;
#else
    (void)vm;
#endif
    return 0;
}

bool cccc_gil_held(const VirtualMachine *vm) {
    return gil_depth_of_caller(vm) > 0;
}

// Gives the GIL, already released, to a thread waiting for it before the
// caller takes it back: unlocking alone can hand the mutex straight back to
// the caller every time.
void cccc_gil_let_waiter_in(Gil *gil, unsigned takes) {
#if !defined(_WIN32) && !defined(_WIN64)
    do
        sched_yield();
    while (atomic_load(&gil->waiting) &&
           atomic_load_explicit(&gil->takes, memory_order_acquire) == takes);
#else
    (void)gil;
    (void)takes;
#endif
}

bool cccc_gil_wanted(const VirtualMachine *vm) {
#if !defined(_WIN32) && !defined(_WIN64)
    Gil *gil = vm->gil_mutex;
    return vm->gil_initialized && atomic_load(&gil->waiting);
#else
    (void)vm;
    return false;
#endif
}

bool cccc_main_enter(VirtualMachine *vm) {
    if (cccc_gil_held(vm))
        return false;
    cccc_gil_acquire_for_host(vm);
    cccc_thrd_main_reclaim(vm);
    return true;
}

void cccc_main_leave(VirtualMachine *vm, bool entered) {
    if (!entered)
        return;
    cccc_thrd_main_park(vm);
    cccc_gil_release_to(vm, 0);
}

// Drops levels a longjmp out of cc_run_at left held (its release is skipped).
// Never touches a GIL another thread owns.
void cccc_gil_release_to(VirtualMachine *vm, int depth) {
    while (gil_depth_of_caller(vm) > depth)
        cccc_gil_release(vm);
}

// Per host thread: every guest thread shares one VirtualMachine.
static _Thread_local bool t_thread_exiting;
static _Thread_local bool t_thread_faulted;

void cccc_thread_exit_begin(void) {
    t_thread_exiting = true;
}

bool cccc_thread_exiting(void) {
    return t_thread_exiting;
}

void cccc_thread_exit_end(void) {
    t_thread_exiting = false;
    t_thread_faulted = false;
}

void cccc_thread_fault_begin(void) {
    t_thread_exiting = true;
    t_thread_faulted = true;
}

bool cccc_thread_faulted(void) {
    return t_thread_faulted;
}

bool cccc_thread_take_fault(void) {
    bool faulted = t_thread_faulted;
    if (faulted)
        cccc_thread_exit_end();
    return faulted;
}

_Thread_local CcSlotSave *cccc_slot_saves;

typedef struct CcCallbackFrame CcCallbackFrame;
struct CcCallbackFrame {
    CcCallbackFrame *previous;
    long long       *floor_bp; // bp of the guest frame that made the native call
    void            *landing;  // pad of the vm_eval that made it, or NULL
    CcUnwindPoint    unwind;
};

static _Thread_local CcCallbackFrame *t_callback_frame;

const void *cc_callback_frame(void) {
    return t_callback_frame;
}

void cccc_unwind_point_save(VirtualMachine *vm, CcUnwindPoint *p) {
    p->gil_depth             = gil_depth_of_caller(vm);
    p->flags                 = vm->flags;
    p->debugger_attached     = vm->dbg.debugger_attached;
    p->callback_frame        = t_callback_frame;
    p->eval_landing          = cccc_eval_landing_current();
    p->slot_saves            = cccc_slot_saves;
    p->run_guard             = cccc_run_guard_current();
}

void cccc_unwind_point_restore_state(VirtualMachine       *vm,
                                     const CcUnwindPoint *p) {
    vm->flags                     = p->flags;
    vm->dbg.debugger_attached     = p->debugger_attached;
}

// The frames the abandoned chains point into are gone: reset, don't read them.
static void unwind_point_restore_chains(const CcUnwindPoint *p) {
    t_callback_frame = p->callback_frame;
    cccc_eval_landing_set(p->eval_landing);
    cccc_slot_saves = p->slot_saves;
    cccc_run_guard_restore(p->run_guard);
}

void cccc_unwind_point_resume(VirtualMachine *vm, const CcUnwindPoint *p) {
    cccc_unwind_point_restore_state(vm, p);
    unwind_point_restore_chains(p);
}

void cccc_unwind_point_restore(VirtualMachine *vm, const CcUnwindPoint *p) {
    if (gil_depth_of_caller(vm) > p->gil_depth)
        cccc_thrd_main_unwinding(vm);
    cccc_unwind_point_restore_state(vm, p);
    unwind_point_restore_chains(p);
    __atomic_store_n(&cc_running_vm, NULL, __ATOMIC_RELAXED);
    cccc_ffi_vm_reset();
    // Last: another thread may run as soon as the GIL is free.
    cccc_gil_release_to(vm, p->gil_depth);
}

void cccc_callback_chains_abandon(void) {
    t_callback_frame = NULL;
    cccc_eval_landing_set(NULL);
    cccc_slot_saves = NULL;
}

void cccc_slot_saves_unwind_to(CcSlotSave *head) {
    while (cccc_slot_saves && cccc_slot_saves != head) {
        CcSlotSave *e = cccc_slot_saves;
        memcpy(e->slot, e->saved, e->size);
        cccc_slot_saves = e->previous;
    }
}

// The outermost callback that a longjmp to `target_bp` leaves, or NULL. Frames
// of a callback itself lie below its floor.
static CcCallbackFrame *callback_left(const long long *target_bp) {
    CcCallbackFrame *outer = NULL;
    for (CcCallbackFrame *f = t_callback_frame; f && target_bp >= f->floor_bp;
         f = f->previous)
        outer = f;
    return outer;
}

bool cccc_callback_longjmp_allowed(const long long *target_bp) {
    for (CcCallbackFrame *f = t_callback_frame; f && target_bp >= f->floor_bp;
         f = f->previous)
        if (!f->landing)
            return false;
    return true;
}

void cccc_callback_longjmp_leave(VirtualMachine *vm, long long *target_bp) {
    CcCallbackFrame *outer = callback_left(target_bp);
    if (!outer)
        return;
    cccc_unwind_point_restore_state(vm, &outer->unwind);
    t_callback_frame = outer->previous;
    cccc_eval_landing_jump(outer->landing);
}

static void strarray_free(StringArray *arr) {
    for (int i = 0; i < arr->len; i++)
        free(arr->data[i]);
    free(arr->data);
    *arr = (StringArray){0};
}

void cc_destroy(VirtualMachine *vm) {
    if (!vm)
        return;

    // If compile_macro_program was interrupted by longjmp (error exit), its
    // hashmap_snapshot is still live in macro_snapshot_backup.  Free it here
    // so it doesn't leak.  All normal return paths clear has_macro_snapshot
    // before calling hashmap_restore, so this branch is only reached on the
    // longjmp error path.
    if (vm->compiler.comptime.has_macro_snapshot) {
        hashmap_deinit(&vm->compiler.comptime.macro_snapshot_backup);
        vm->compiler.comptime.has_macro_snapshot = false;
    }

    // Before threads: a library thread may still be running a callback.
    cc_ffi_closures_free(vm);
    cccc_thrd_cleanup(vm);
    cccc_gil_destroy(vm);
    if (vm->comptime_hooks)
        vm->comptime_hooks->registry_free(vm);

    if ((vm->flags & CCCC_MEMORY_LEAK_DETECT) && vm->heap_alloc)
        report_leaks(vm);

    clear_fault_text(vm);

    // Release reserved virtual ranges (base pointers never moved)
    if (vm->text_seg)
        cccc_vm_release(vm->text_seg,
                        (size_t)vm->poolsize_max * sizeof(InstrWord));
    // A thread that still runs may be in a host call on the program's memory,
    // such as a timed wait on a condition variable there.
    bool keep = vm->threads_outlive;
    if (vm->data_seg && !keep)
        cccc_vm_release(vm->data_seg, (size_t)vm->poolsize_max);
    if (vm->stack_seg && !keep)
        cccc_vm_release(vm->stack_seg,
                        (size_t)vm->poolsize_max * sizeof(long long));
    if (vm->heap_seg && !keep)
        cccc_vm_release(vm->heap_seg, (size_t)vm->poolsize_max);
    // TLS templates (malloc'd) and main-thread copies (reserved)
    free(vm->tls_template);
    vm->tls_template      = NULL;
    vm->tls_template_size = 0;
    vm->tls_template_cap  = 0;
    if (vm->main_tls_seg && !keep)
        cccc_vm_release(vm->main_tls_seg, (size_t)vm->poolsize_max);
    vm->main_tls_seg    = NULL;
    vm->tls_live_size   = 0;
    free(vm->ct_tls_template);
    vm->ct_tls_template      = NULL;
    vm->ct_tls_template_size = 0;
    vm->ct_tls_template_cap  = 0;
    if (vm->ct_tls_seg)
        cccc_vm_release(vm->ct_tls_seg, (size_t)vm->poolsize_max);
    vm->ct_tls_seg       = NULL;
    vm->ct_tls_live_size = 0;
    vm->current_tls_seg  = NULL;
    vm->current_tls_size = 0;
    vm->unsized_slots   = 0;
    // return_buffer is part of data_seg, no need to free separately
    profile_counts_free(vm->vm_profile_run);
    profile_counts_free(vm->vm_profile_comptime);
    vm->vm_profile_run      = NULL;
    vm->vm_profile_comptime = NULL;
    cccc_signal_frames_free_all(vm);

    // Free VM runtime HashMaps. Integer keys (keylen == -1) are skipped by
    // hashmap_deinit. Heap-allocated values must be freed first.
    cc_race_free(vm);

    // Free compiler HashMaps. Keys are owned by the HashMap (copied on
    // insert); values are integers, arena-allocated, or freed separately.
    hashmap_deinit(&vm->compiler.included_headers);

    // Provenance entries are malloc'd values under integer keys.
    if (vm->provenance.buckets) {
        for (int i = 0; i < vm->provenance.capacity; i++) {
            HashEntry *entry = &vm->provenance.buckets[i];
            if (entry->key && entry->key != (char *)-1)
                free(entry->val);
        }
        hashmap_deinit(&vm->provenance);
    }

    hashmap_deinit(&vm->live_epochs);
    free(vm->frame_epochs.bps);
    free(vm->frame_epochs.epochs);
    free(vm->frame_epochs.depths);
    free(vm->saved_links.at);
    free(vm->stack_intervals.iv);
    free(vm->frame_ranges.at);
    free(vm->compiler.frame_ranges.at);

    cc_safety_heap_destroy(vm);
    heap_alloc_destroy(vm->heap_alloc);
    vm->heap_alloc = NULL;
    free(vm->frame_allocs.ptrs);

    // Free the heap-reclamation mark stack
    if (vm->heap_marks.bps)
        free(vm->heap_marks.bps);
    if (vm->heap_marks.depths)
        free(vm->heap_marks.depths);
    if (vm->heap_marks.marks)
        free(vm->heap_marks.marks);

    // Free macros HashMap (Macro values are arena-allocated; do not free them)
    hashmap_deinit(&vm->compiler.macros);

    // Free #pragma GCC diagnostic stack
    if (vm->compiler.diag_stack_warnings)
        free(vm->compiler.diag_stack_warnings);
    if (vm->compiler.diag_stack_werror)
        free(vm->compiler.diag_stack_werror);

    // Free #pragma pack stack
    if (vm->compiler.pack_stack_names) {
        for (int i = 0; i < vm->compiler.pack_stack_depth; i++)
            free(vm->compiler.pack_stack_names[i]);
        free(vm->compiler.pack_stack_names);
    }
    if (vm->compiler.pack_stack)
        free(vm->compiler.pack_stack);
    free(vm->compiler.visibility_stack);
    free(vm->compiler.gcc_opts_stack);

    // Free comptime/emit context stack
    if (vm->compiler.comptime.ctx_stack)
        free(vm->compiler.comptime.ctx_stack);

    // Free suite stack and any unconsumed current_suite (e.g. after longjmp)
    if (vm->compiler.test.current_suite)
        free(vm->compiler.test.current_suite);
    if (vm->compiler.test.suite_len_stack)
        free(vm->compiler.test.suite_len_stack);

    // Free macro-scope snapshot stack
    if (vm->compiler.comptime.macro_scope_stack)
        free(vm->compiler.comptime.macro_scope_stack);

    // Free pragma_once HashMap
    hashmap_deinit(&vm->compiler.pragma_once);

    // Free include_guards HashMap
    hashmap_deinit(&vm->compiler.include_guards);

    // Free guard_macros HashMap (set of macro names used as include guards)
    hashmap_deinit(&vm->compiler.guard_macros);

    // Free command_line_inputs HashMap (investigation) -- borrowed
    // keys (main.c's input_files[] strings), so _borrowed is correct here.
    hashmap_deinit_borrowed(&vm->compiler.command_line_inputs);
    hashmap_deinit(&vm->compiler.shown_warnings);

    // Free dynamic patch tables
    if (vm->compiler.call_patches)
        free(vm->compiler.call_patches);
    if (vm->compiler.func_addr_patches)
        free(vm->compiler.func_addr_patches);
    if (vm->compiler.data_relocs)
        free(vm->compiler.data_relocs);
    if (vm->compiler.tls_relocs)
        free(vm->compiler.tls_relocs);
    if (vm->compiler.ctor_list)
        free(vm->compiler.ctor_list);
    if (vm->compiler.dtor_list)
        free(vm->compiler.dtor_list);

    for (int i = 0; i < vm->compiler.cdata_count; i++) {
        HostData *hd = &vm->compiler.cdata_table[i];
        if (hd->init) {
            free(hd->addr);
            free(hd->init);
        }
        free(hd->name);
    }
    free(vm->compiler.cdata_table);
    free(vm->compiler.cdata_relocs);

    // Free FFI table
    if (vm->compiler.ffi_table) {
        for (int i = 0; i < vm->compiler.ffi_count; i++) {
            free(vm->compiler.ffi_table[i].name);
        }
        free(vm->compiler.ffi_table);
    }
    free(vm->compiler.asm_passthru_src);
    free(vm->compiler.ffi_sigs);
    cc_ffi_cif_cache_free(vm);
    free(vm->compiler.incomplete_copies);

    for (int i = 0; i < vm->dynlib_count; i++) {
        DynamicLibrary *lib = &vm->dynlibs[i];
        if (lib->handle && !lib->is_closed) {
#if defined(_WIN32) || defined(_WIN64)
            if (lib->path)
                FreeLibrary((HMODULE)lib->handle);
#else
            dlclose(lib->handle);
#endif
        }
        free(lib->path);
    }
    for (int i = 0; i < vm->dynsym_count; i++)
        free(vm->dynsyms[i].name);
    free(vm->dynlibs);
    free(vm->dynsyms);
    free(vm->dyn_error);
    vm->dyn_error = NULL;

    cc_ffi_clear_allow_list(vm);
    free(vm->ffi_allow_list);
    vm->ffi_allow_list     = NULL;
    vm->ffi_allow_capacity = 0;
    cc_ffi_clear_deny_list(vm);
    free(vm->ffi_deny_list);
    vm->ffi_deny_list     = NULL;
    vm->ffi_deny_capacity = 0;

    vm->error_message = NULL; // arena memory

    strarray_free(&vm->compiler.include_paths);
    strarray_free(&vm->compiler.after_include_paths);
    strarray_free(&vm->compiler.native_flags);
    strarray_free(&vm->compiler.library_dirs);
    // The libraries stay loaded: they may have threads and exit handlers.
    free(vm->compiler.linked_libs);
    cc_forget_declarations(vm);

    // Free input files array
    if (vm->compiler.input_files)
        free(vm->compiler.input_files);
    hashmap_deinit(&vm->compiler.input_file_slots);
    cc_deps_free_all(vm);

    // Free URL cache directory
    if (vm->compiler.url_cache_dir)
        free(vm->compiler.url_cache_dir);

    // Free URL to path map
    hashmap_deinit(&vm->compiler.url_to_path);

    // Free include_cache HashMap (values are malloc'd path strings)
    if (vm->compiler.include_cache.buckets) {
        for (int i = 0; i < vm->compiler.include_cache.capacity; i++) {
            HashEntry *entry = &vm->compiler.include_cache.buckets[i];
            if (entry->key && entry->key != (void *)-1 && entry->val)
                free(entry->val);
        }
        hashmap_deinit(&vm->compiler.include_cache);
    }

    // Free file buffers
    if (vm->compiler.file_buffers.data) {
        for (int i = 0; i < vm->compiler.file_buffers.len; i++)
            free(vm->compiler.file_buffers.data[i]);
        free(vm->compiler.file_buffers.data);
    }

    // Free emit_directives (strdup'd strings + data array)
    if (vm->compiler.emit_directives.data) {
        for (int i = 0; i < vm->compiler.emit_directives.len; i++)
            free(vm->compiler.emit_directives.data[i]);
        free(vm->compiler.emit_directives.data);
    }
    free(vm->compiler.emit_directives_tu_starts);

    // Free comptime_pending_includes data array (strings are arena-allocated)
    free(vm->compiler.comptime_pending_includes.data);

    // Free pragma_link_libs (strdup'd strings + data array;)
    if (vm->compiler.pragma_link_libs.data) {
        for (int i = 0; i < vm->compiler.pragma_link_libs.len; i++)
            free(vm->compiler.pragma_link_libs.data[i]);
        free(vm->compiler.pragma_link_libs.data);
    }

    free(vm->atexit_handlers);
    free(vm->at_quick_exit_handlers);

    // Free linked programs array
    free(vm->compiler.link_progs);
    free(vm->compiler.global_aliases);
    hashmap_deinit(&vm->compiler.global_decl_map);

    Compiler *c = &vm->compiler;
    if (c->has_cli_macro_snapshot)
        hashmap_deinit(&c->cli_macro_snapshot);
    for (int i = 0; i < c->input_macro_count; i++)
        hashmap_deinit(&c->input_macros[i]);
    free(c->input_macros);
    for (int i = 0; i < c->macro_view_count; i++) {
        hashmap_deinit(c->macro_views[i]);
        free(c->macro_views[i]);
    }
    free(c->macro_views);
    hashmap_deinit(&c->macro_log);
    hashmap_deinit(&c->cccc_only_files);
    hashmap_deinit(&c->include_children);
    hashmap_deinit(&c->cccc_only_cache);
    hashmap_deinit(&c->included_from);
    hashmap_deinit(&c->cccc_bundled_files);
    hashmap_deinit(&c->cccc_bundled_include_dirs);
    hashmap_deinit(&c->captured_include_targets);
    hashmap_deinit(&c->canon_path_memo);
    hashmap_deinit(&c->emit_include_paths);
    hashmap_deinit(&c->comptime.comptime_decl_index);
    hashmap_deinit(&c->comptime.comptime_tag_index);
    hashmap_deinit_borrowed(&c->comptime.comptime_decl_ends);
    hashmap_deinit(&c->spliced_aggs);
    hashmap_deinit(&c->struct_fn_decls);
    for (FileAsmRecord *a = c->file_asms, *next; a; a = next) {
        next = a->next;
        free(a);
    }
    for (ComptimeDeclRecord *d = c->comptime.comptime_decls, *next; d; d = next) {
        next = d->next;
        free(d->name);
        free(d);
    }
    for (StaticAssertRecord *s = c->static_asserts, *next; s; s = next) {
        next = s->next;
        free(s);
    }

    // Free source map and index (debugger)
    free(vm->compiler.dead_marks);
    free(vm->compiler.text_holes);
    free(vm->dbg.source_map);
    free(vm->dbg.debug_symbols);
    free(vm->dbg.source_index);
    free(vm->dbg.frame_records.v);
    free(vm->comptime_frames.v);

    cc_debug_clear_watchpoints(vm);

    // Free scope HashMap buckets (heap-allocated; not in the arena)
    for (Scope *sc = vm->compiler.scope; sc; sc = sc->next) {
        hashmap_deinit_borrowed(&sc->var_map);
        hashmap_deinit_borrowed(&sc->tag_map);
    }

    // Every scope new_scope() made, including the template bindings and the
    // preparse scopes that are no longer on the chain.
    for (Scope *sc = vm->compiler.all_scopes; sc; sc = sc->owned_next) {
        hashmap_deinit_borrowed(&sc->var_map);
        hashmap_deinit_borrowed(&sc->tag_map);
    }

    // Free macro_context_scope HashMap buckets — this scope was entered by
    // parse() and stashed by compile_macro_program, then temporarily spliced
    // into the scope chain during macro execution.  After cc_expand_macros
    // restores scope_before->next it is no longer reachable from the head of
    // the chain, so the main loop above misses it.
    if (vm->compiler.comptime.macro_context_scope) {
        hashmap_deinit_borrowed(&vm->compiler.comptime.macro_context_scope->var_map);
        hashmap_deinit_borrowed(&vm->compiler.comptime.macro_context_scope->tag_map);
    }

    // Free test function records (test_fns linked list)
    for (TestFnRecord *r = vm->compiler.test.test_fns, *nr; r; r = nr) {
        nr = r->next;
        free(r->name);
        free(r->display_name);
        free(r->suite);
        free(r->error_pat);
        free(r->test_flags);
        free(r->expect_stderr);
        free(r->reject_stderr);
        free(r->expect_stdout);
        free(r->reject_stdout);
        if (r->ret_kind == RET_STR)
            free(r->ret_expect.ret_str);
        else if (r->ret_kind == RET_STRUCT) {
            cc_free_ret_fields(r->ret_expect.ret_fields);
            free(r->ret_struct_text);
        }
        for (int i = 0; i < r->test_ffi_allow_count; i++)
            free(r->test_ffi_allow[i]);
        free(r->test_ffi_allow);
        free(r);
    }
    vm->compiler.test.test_fns = NULL;

    // Free test setup/teardown records (test_setups linked list)
    for (TestSetupRecord *s = vm->compiler.test.test_setups, *ns; s; s = ns) {
        ns = s->next;
        free(s->fn_name);
        free(s->name_pat);
        free(s->suite);
        free(s);
    }
    vm->compiler.test.test_setups = NULL;

    // Free build factory records
    for (BuildTargetFnRecord *b = vm->compiler.test.build_target_fns, *nb; b;
         b                      = nb) {
        nb = b->next;
        free(b->name);
        free(b);
    }
    vm->compiler.test.build_target_fns = NULL;


    // Destroy parser arena (frees all tokens, AST nodes, preprocessor state)
    arena_destroy(&vm->compiler.parser_arena);
}

void cc_include(VirtualMachine *vm, const char *path) {
    strarray_push(&vm->compiler.include_paths, strdup(path));
}

void cc_include_after(VirtualMachine *vm, const char *path) {
    strarray_push(&vm->compiler.after_include_paths, strdup(path));
}

void cc_library_dir(VirtualMachine *vm, const char *path) {
    strarray_push(&vm->compiler.library_dirs, strdup(path));
}

void cc_define(VirtualMachine *vm, char *name, char *buf) {
    define_macro(vm, name, buf);
}

void cc_undef(VirtualMachine *vm, char *name) {
    undef_macro(vm, name);
}

void cc_set_asm_callback(VirtualMachine *vm, AsmCallback callback,
                         void *user_data) {
    vm->compiler.asm_callback  = callback;
    vm->compiler.asm_user_data = user_data;
}

static void cc_ffi_list_add(char ***list, int *count, int *capacity,
                            const char *name) {
    if (!name || !*name)
        return;
    size_t len = strlen(name);
    for (int i = 0; i < *count; i++) {
        if (strlen((*list)[i]) == len && memcmp((*list)[i], name, len) == 0)
            return;
    }
    if (*count >= *capacity) {
        *capacity = *capacity ? *capacity * 2 : 8;
        *list     = realloc(*list, (size_t)*capacity * sizeof(char *));
        if (!*list)
            error("cc_ffi_list_add: realloc failed");
    }
    (*list)[(*count)++] = strdup(name);
}

void cc_ffi_allow(VirtualMachine *vm, const char *name) {
    if (!vm)
        error("cc_ffi_allow: vm is NULL");
    cc_ffi_list_add(&vm->ffi_allow_list, &vm->ffi_allow_count,
                    &vm->ffi_allow_capacity, name);
}

void cc_ffi_deny(VirtualMachine *vm, const char *name) {
    if (!vm)
        error("cc_ffi_deny: vm is NULL");
    cc_ffi_list_add(&vm->ffi_deny_list, &vm->ffi_deny_count,
                    &vm->ffi_deny_capacity, name);
}

void cc_ffi_clear_allow_list(VirtualMachine *vm) {
    if (!vm)
        return;
    for (int i = 0; i < vm->ffi_allow_count; i++)
        free(vm->ffi_allow_list[i]);
    vm->ffi_allow_count = 0;
}

void cc_ffi_clear_deny_list(VirtualMachine *vm) {
    if (!vm)
        return;
    for (int i = 0; i < vm->ffi_deny_count; i++)
        free(vm->ffi_deny_list[i]);
    vm->ffi_deny_count = 0;
}

// Library functions registered while `registering_stdlib` is set. Names the
// compiler reserves (`__cccc_*`, `__builtin_*`) are never library functions.
static int stdlib_tag(VirtualMachine *vm, const char *name) {
    return vm->compiler.registering_stdlib > 0 && strncmp(name, "__", 2) != 0;
}

static CcNativeOwner native_owner(VirtualMachine *vm, const char *name) {
    // Not here: what allocates, calls back, or reads the locale or a FILE.
    static const char *const lock_free[] = {
        "bcmp",    "bcopy",   "bzero",   "memccpy", "memchr",  "memcmp",
        "memcpy",  "memmem",  "memmove", "memrchr", "memset",  "stpcpy",
        "stpncpy", "strcat",  "strchr",  "strcmp",  "strcpy",  "strcspn",
        "strlcat", "strlcpy", "strlen",  "strncat", "strncmp", "strncpy",
        "strnlen", "strpbrk", "strrchr", "strsep",  "strspn",  "strstr",
        "strtok",  "strtok_r", "wcscat", "wcschr",  "wcscmp",  "wcscpy",
        "wcslen",  "wcsncat", "wcsncmp", "wcsncpy", "wcsrchr", "wcsstr",
        "wmemchr", "wmemcmp", "wmemcpy", "wmemmove", "wmemset",
    };
    if (!vm->compiler.registering_stdlib)
        return vm->embedded ? CC_NATIVE_HOST : CC_NATIVE_LIBRARY;
    for (size_t i = 0; i < sizeof lock_free / sizeof *lock_free; i++)
        if (!strcmp(name, lock_free[i]))
            return CC_NATIVE_LOCK_FREE;
    return CC_NATIVE_LIBRARY;
}

void cc_register_cfunc(VirtualMachine *vm, const char *name, void *func_ptr,
                       int num_args, int returns_double) {
    cc_register_cfunc_ex(vm, name, func_ptr, num_args, returns_double, 0);
}

// Tri-state return-type encoding used by cc_register_cfunc[_ex|_variadic]
// and cc_dlsym: 0 = long long, 1 = double, 2 = float.
static void set_return_kind(ForeignFunc *ff, int returns_double_param) {
    ff->returns_double = (returns_double_param == 1);
    ff->returns_float  = (returns_double_param == 2);
}

static int get_return_kind(ForeignFunc *ff) {
    return ff->returns_float ? 2 : ff->returns_double ? 1 : 0;
}

static ForeignFunc *find_registered_ffi(VirtualMachine *vm, const char *name) {
    size_t name_len = strlen(name);
    for (int i = 0; i < vm->compiler.ffi_count; i++) {
        ForeignFunc *ff = &vm->compiler.ffi_table[i];
        if (ff->name && ff->name_len == name_len &&
            memcmp(ff->name, name, name_len) == 0)
            return ff;
    }
    return NULL;
}

static void ensure_ffi_capacity(VirtualMachine *vm, const char *caller) {
    if (vm->compiler.ffi_count < vm->compiler.ffi_capacity)
        return;

    vm->compiler.ffi_capacity =
        vm->compiler.ffi_capacity ? vm->compiler.ffi_capacity * 2 : 32;
    vm->compiler.ffi_table =
        realloc(vm->compiler.ffi_table,
                vm->compiler.ffi_capacity * sizeof(ForeignFunc));
    if (!vm->compiler.ffi_table)
        error("%s: realloc failed", caller);
}

void cc_register_cfunc_ex(VirtualMachine *vm, const char *name, void *func_ptr,
                          int num_args, int returns_double,
                          uint64_t double_arg_mask) {
    if (!vm)
        error("cc_register_cfunc_ex: vm is NULL");
    if (!name || !func_ptr)
        error("cc_register_cfunc_ex: name or func_ptr is NULL");

    ForeignFunc *existing = find_registered_ffi(vm, name);
    if (existing) {
        existing->func_ptr = func_ptr;
        existing->num_args = num_args;
        set_return_kind(existing, returns_double);
        existing->is_variadic            = 0;
        existing->num_fixed_args         = num_args;
        existing->double_arg_mask        = double_arg_mask;
        existing->is_dynamic_placeholder = 0;
        existing->is_stdlib              = stdlib_tag(vm, name);
        existing->verdict.owner          = native_owner(vm, name);
        return;
    }

    ensure_ffi_capacity(vm, "cc_register_cfunc_ex");

    // Add function to registry (non-variadic)
    vm->compiler.ffi_table[vm->compiler.ffi_count++] =
        (ForeignFunc){.name            = strdup(name),
                      .name_len        = strlen(name),
                      .func_ptr        = func_ptr,
                      .num_args        = num_args,
                      .returns_double  = (returns_double == 1),
                      .returns_float   = (returns_double == 2),
                      .is_variadic     = 0,
                      .num_fixed_args  = num_args,
                      .double_arg_mask = double_arg_mask,
                      .is_stdlib       = stdlib_tag(vm, name),
                      .verdict.owner   = native_owner(vm, name)};
}

static HostData *find_cdata(VirtualMachine *vm, const char *name) {
    size_t name_len = strlen(name);
    for (int i = 0; i < vm->compiler.cdata_count; i++) {
        HostData *hd = &vm->compiler.cdata_table[i];
        if (hd->name_len == name_len && memcmp(hd->name, name, name_len) == 0)
            return hd;
    }
    return NULL;
}

static HostData *new_cdata(VirtualMachine *vm, const char *name) {
    HostData *hd = find_cdata(vm, name);
    if (hd) {
        hd->is_stdlib = stdlib_tag(vm, name);
        if (hd->init) {
            free(hd->addr);
            free(hd->init);
            hd->init = NULL;
        }
        return hd;
    }
    if (vm->compiler.cdata_count == vm->compiler.cdata_capacity) {
        int cap =
            vm->compiler.cdata_capacity ? vm->compiler.cdata_capacity * 2 : 16;
        HostData *grown =
            realloc(vm->compiler.cdata_table, (size_t)cap * sizeof *grown);
        if (!grown)
            error("cc_register_cdata: realloc failed");
        vm->compiler.cdata_table    = grown;
        vm->compiler.cdata_capacity = cap;
    }
    hd  = &vm->compiler.cdata_table[vm->compiler.cdata_count++];
    *hd = (HostData){.name      = strdup(name),
                     .name_len  = strlen(name),
                     .is_stdlib = stdlib_tag(vm, name)};
    return hd;
}

int cc_register_cdata(VirtualMachine *vm, const char *name, void *addr,
                      size_t size) {
    if (!vm || !name || !addr)
        return -1;
    HostData *hd = new_cdata(vm, name);
    hd->addr     = addr;
    hd->size     = size;
    return 0;
}

void *cc_register_cdata_owned(VirtualMachine *vm, const char *name, size_t size,
                              const void *init) {
    if (!vm || !name || !size)
        return NULL;
    void *slot  = calloc(1, size);
    void *saved = calloc(1, size);
    if (!slot || !saved) {
        free(slot);
        free(saved);
        return NULL;
    }
    if (init) {
        memcpy(slot, init, size);
        memcpy(saved, init, size);
    }
    HostData *hd = new_cdata(vm, name);
    hd->addr     = slot;
    hd->size     = size;
    hd->init     = saved;
    return slot;
}

void *cc_cdata_addr(VirtualMachine *vm, const char *name) {
    HostData *hd = vm && name ? find_cdata(vm, name) : NULL;
    return hd ? hd->addr : NULL;
}

int cc_register_cdata_placeholder(VirtualMachine *vm, const char *name) {
    if (!vm || !name)
        return -1;
    if (find_cdata(vm, name))
        return 0;
    new_cdata(vm, name)->placeholder = true;
    return 0;
}

void cc_add_cdata_reloc(VirtualMachine *vm, HostDataReloc reloc) {
    if (vm->compiler.cdata_reloc_count == vm->compiler.cdata_reloc_capacity) {
        int            cap = vm->compiler.cdata_reloc_capacity
                                 ? vm->compiler.cdata_reloc_capacity * 2
                                 : 16;
        HostDataReloc *grown =
            realloc(vm->compiler.cdata_relocs, (size_t)cap * sizeof *grown);
        if (!grown)
            error("out of memory");
        vm->compiler.cdata_relocs         = grown;
        vm->compiler.cdata_reloc_capacity = cap;
    }
    vm->compiler.cdata_relocs[vm->compiler.cdata_reloc_count++] = reloc;
}

void cc_patch_cdata_relocs(VirtualMachine *vm) {
    cc_patch_new_cdata_relocs(vm, 0);
}

void cc_patch_new_cdata_relocs(VirtualMachine *vm, int first) {
    for (int i = first; i < vm->compiler.cdata_reloc_count; i++) {
        HostDataReloc *r    = &vm->compiler.cdata_relocs[i];
        void          *addr = vm->compiler.cdata_table[r->cdata].addr;
        if (!addr)
            continue;
        long long host = (long long)(intptr_t)addr + r->addend;
        memcpy((r->tls ? vm->tls_template : vm->data_seg) + r->slot, &host,
               sizeof host);
    }
}

static void reset_cdata(VirtualMachine *vm) {
    for (int i = 0; i < vm->compiler.cdata_count; i++) {
        HostData *hd = &vm->compiler.cdata_table[i];
        if (hd->init)
            memcpy(hd->addr, hd->init, hd->size);
    }
}

// Reserves an FFI slot for an -fasm-passthru thunk; cc_asm_passthru_flush
// fills in func_ptr once the batch is compiled.
int cc_register_asm_passthru_slot(VirtualMachine *vm, const char *name) {
    ensure_ffi_capacity(vm, "cc_register_asm_passthru_slot");
    int idx                     = vm->compiler.ffi_count++;
    vm->compiler.ffi_table[idx] = (ForeignFunc){.name            = strdup(name),
                                                .name_len        = strlen(name),
                                                .num_args        = 1,
                                                .num_fixed_args  = 1,
                                                .is_asm_passthru = 1};
    return idx;
}

void cc_register_variadic_cfunc(VirtualMachine *vm, const char *name,
                                void *func_ptr, int num_fixed_args,
                                int returns_double) {
    if (!vm)
        error("cc_register_variadic_cfunc: vm is NULL");
    if (!name || !func_ptr)
        error("cc_register_variadic_cfunc: name or func_ptr is NULL");

    ForeignFunc *existing = find_registered_ffi(vm, name);
    if (existing) {
        existing->func_ptr = func_ptr;
        existing->num_args = num_fixed_args;
        set_return_kind(existing, returns_double);
        existing->is_variadic            = 1;
        existing->num_fixed_args         = num_fixed_args;
        existing->double_arg_mask        = 0;
        existing->is_dynamic_placeholder = 0;
        existing->is_stdlib              = stdlib_tag(vm, name);
        existing->verdict.owner          = native_owner(vm, name);
        return;
    }

    ensure_ffi_capacity(vm, "cc_register_variadic_cfunc");

    // Add variadic function to registry. num_args is set to num_fixed_args
    // and stays that way -- CALLF/CALLN never update it; both instead
    // carry the real per-callsite argument count as an instruction operand
    // and use that directly. num_args here is only a placeholder for
    // registration bookkeeping, not a value any dispatch path should read
    // for a variadic entry.
    vm->compiler.ffi_table[vm->compiler.ffi_count++] = (ForeignFunc){
        .name           = strdup(name),
        .name_len       = strlen(name),
        .func_ptr       = func_ptr,
        .num_args       = num_fixed_args,
        .returns_double = (returns_double == 1),
        .returns_float  = (returns_double == 2),
        .is_variadic    = 1,
        .num_fixed_args = num_fixed_args,
        .double_arg_mask =
            0, // Variadic functions don't use mask - doubles passed as bits
        .is_stdlib     = stdlib_tag(vm, name),
        .verdict.owner = native_owner(vm, name)};
}

int cc_dlsym(VirtualMachine *vm, const char *name, void *func_ptr, int num_args,
             int returns_double) {
    if (!vm || !name || !func_ptr)
        return -1;

    size_t name_len = strlen(name);
    for (int i = 0; i < vm->compiler.ffi_count; i++) {
        if (vm->compiler.ffi_table[i].name_len == name_len &&
            memcmp(vm->compiler.ffi_table[i].name, name, name_len) == 0) {
            if (vm->compiler.ffi_table[i].num_args != num_args ||
                get_return_kind(&vm->compiler.ffi_table[i]) != returns_double) {
                fprintf(stderr, "error: FFI function '%s' signature mismatch\n",
                        name);
                return -1;
            }
            vm->compiler.ffi_table[i].func_ptr = func_ptr;
            return 0;
        }
    }

    fprintf(stderr, "error: FFI function '%s' not found in bytecode\n", name);
    return -1;
}

int cc_dlopen(VirtualMachine *vm, const char *lib_path) {
    if (!vm)
        return -1;

#ifdef _WIN32
    HMODULE handle;
    if (lib_path) {
        // Open the specified dynamic library
        handle = LoadLibraryA(lib_path);
        if (!handle) {
            DWORD err = GetLastError();
            fprintf(stderr,
                    "error: failed to load library %s: error code %lu\n",
                    lib_path, err);
            return -1;
        }
    } else {
        // For searching all loaded libraries, use NULL handle in GetProcAddress
        handle = NULL;
    }
#else
    void *handle = dlopen(lib_path, RTLD_LAZY);
    if (!handle && lib_path) {
        fprintf(stderr, "error: failed to load library %s: %s\n", lib_path,
                dlerror());
        return -1;
    }
#endif

    int success_count = 0;
    int total_count   = vm->compiler.ffi_count;

    // Try to resolve each FFI function
    for (int i = 0; i < vm->compiler.ffi_count; i++) {
        ForeignFunc *ff = &vm->compiler.ffi_table[i];

        // Thunks are resolved by cc_asm_passthru_flush, not from a library.
        if (ff->is_asm_passthru) {
            total_count--;
            continue;
        }
        // A registered function keeps its own entry point: dlsym searches
        // the library's dependencies too, and would swap a cccc wrapper
        // (thrd_create) for libc's. A match still counts as resolved.
        bool keep = !ff->is_dynamic_placeholder && ff->func_ptr;

#ifdef _WIN32
        // Look up the symbol
        void *func_ptr = GetProcAddress(handle, ff->name);
        if (!func_ptr) {
            DWORD err = GetLastError();
            if (vm->debug_vm)
                fprintf(
                    stderr,
                    "warning: failed to resolve symbol '%s': error code %lu\n",
                    ff->name, err);
        } else {
            if (!keep)
                ff->func_ptr = func_ptr;
            if (ff->extern_requested)
                ff->is_stdlib = 0;
            success_count++;
            if (vm->debug_vm)
                printf("Resolved FFI function '%s' at %p\n", ff->name,
                       func_ptr);
        }
#else
        // Clear any previous error
        dlerror();

        // Look up the symbol
        void       *func_ptr = dlsym(handle, ff->name);
        const char *error    = dlerror();

        if (error) {
            if (vm->debug_vm)
                fprintf(stderr, "warning: failed to resolve symbol '%s': %s\n",
                        ff->name, error);
        } else {
            if (!keep)
                ff->func_ptr = func_ptr;
            if (ff->extern_requested)
                ff->is_stdlib = 0;
            success_count++;
            if (vm->debug_vm)
                printf("Resolved FFI function '%s' at %p\n", ff->name,
                       func_ptr);
        }
#endif
    }

    for (int i = 0; i < vm->compiler.cdata_count; i++) {
        HostData *hd = &vm->compiler.cdata_table[i];
        if (!hd->placeholder || hd->addr)
            continue;
        total_count++;
#ifdef _WIN32
        void *addr = (void *)GetProcAddress(handle, hd->name);
#else
        void *addr = dlsym(handle, hd->name);
#endif
        if (addr) {
            hd->addr = addr;
            success_count++;
        }
    }

    // A library that resolves nothing is wrong unless the program still has
    // externs to resolve: those are reported by name once every library has
    // loaded.
    bool externs_pending = false;
    for (int i = 0; i < vm->compiler.ffi_count; i++) {
        const ForeignFunc *ff  = &vm->compiler.ffi_table[i];
        externs_pending       |= ff->is_dynamic_placeholder &&
                                 (!ff->func_ptr || ff->func_ptr == (void *)1);
    }
    for (int i = 0; i < vm->compiler.cdata_count; i++) {
        const HostData *hd  = &vm->compiler.cdata_table[i];
        externs_pending    |= hd->placeholder && hd->referenced && !hd->addr;
    }
    if (success_count == 0 && total_count > 0 && externs_pending) {
#ifdef _WIN32
        if (lib_path)
            FreeLibrary(handle);
#else
        if (lib_path)
            dlclose(handle);
#endif
        return 0;
    }
    if (success_count == 0 && total_count > 0) {
        fprintf(stderr, "error: no FFI functions could be resolved\n");
#ifdef _WIN32
        if (lib_path)
            FreeLibrary(handle);
#else
        if (lib_path)
            dlclose(handle);
#endif
        return -1;
    }

    if (vm->debug_vm)
        printf("Loaded %d/%d FFI functions from %s\n", success_count,
               total_count, lib_path ? lib_path : "default libraries");

    // Don't close! Function pointers are still in use!
    // dlclose(handle); <- NO! BAD!
    return 0;
}

#ifndef PATH_MAX
#define PATH_MAX 256
#endif

// Get the platform-specific path of the standard C library
static const char *find_libc() {
#ifdef _WIN32
    // On Windows, LoadLibrary searches system paths, so return just the name
    return "msvcrt.dll";
#else
    static char  path[PATH_MAX];
    const char  *libname;
    const char **search_paths;

#ifdef __APPLE__
    libname                   = "libSystem.dylib";
    const char *apple_paths[] = {"/usr/lib/", NULL};
    search_paths              = apple_paths;
#elif defined(__linux__)
    libname                   = "libc.so.6";
    const char *linux_paths[] = {"/lib64/",   "/lib/x86_64-linux-gnu/",
                                 "/lib/",     "/usr/lib64/",
                                 "/usr/lib/", NULL};
    search_paths              = linux_paths;
#elif defined(__FreeBSD__)
    libname                     = "libc.so.7";
    const char *freebsd_paths[] = {"/lib/", "/usr/lib/", NULL};
    search_paths                = freebsd_paths;
#else
    libname                     = "libc.so";
    const char *default_paths[] = {"/lib/", "/usr/lib/", NULL};
    search_paths                = default_paths;
#endif

    // Try to find the library in standard locations
    for (const char **p = search_paths; *p; p++) {
        if (snprintf(path, sizeof(path), "%s%s", *p, libname) < sizeof(path)) {
            if (access(path, F_OK) == 0)
                return path;
        }
    }
    // Fallback to just the library name if full path not found
    return libname;
#endif
}

int cc_load_libc(VirtualMachine *vm) {
    const char *libc_path = find_libc();
    if (vm->debug_vm)
        printf("Loading standard C library: %s\n", libc_path);
    return cc_dlopen(vm, libc_path);
}

int         ffi_index_for_obj(VirtualMachine *vm, Obj *obj);
const char *obj_external_name(Obj *obj);

// The name of `obj` for dlsym, which takes an __asm__ label without the
// underscore of Mach-O.
static const char *symbol_name(Obj *obj) {
    const char *name = obj_external_name(obj);
#ifdef __APPLE__
    if (name && obj_attr(obj)->asm_label && name[0] == '_')
        name++;
#endif
    return name;
}

static bool links_libc(VirtualMachine *vm) {
    if (vm->compiler.libc_requested)
        return true;
    for (int i = 0; i < vm->compiler.pragma_link_libs.len; i++)
        if (!strcmp(vm->compiler.pragma_link_libs.data[i], "c"))
            return true;
    return false;
}

static void *libc_handle(void) {
#ifdef _WIN32
    return NULL;
#else
    static void *libc;
    if (!libc) {
        const char *path = find_libc();
#if defined(__has_feature)
#if __has_feature(memory_sanitizer)
        // Finds MSan's allocators first; its free() rejects libc's own blocks.
        path = NULL;
#endif
#endif
        libc = dlopen(path, RTLD_LAZY);
    }
    return libc;
#endif
}

bool cc_libc_has(const char *name) {
#ifdef _WIN32
    return false;
#else
    void *libc = libc_handle();
    return libc && dlsym(libc, name);
#endif
}

#ifndef _WIN32
static void *try_library(const char *dir, const char *file) {
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s/%s", dir, file);
    return dlopen(path, RTLD_LAZY);
}

// lib<name>.so belongs to the development package and can be a linker script;
// a machine that only runs programs has lib<name>.so.<version>.
static void *try_versions(const char *dir, const char *file) {
    void          *handle = NULL;
    size_t         len    = strlen(file);
    DIR           *d      = opendir(dir);
    struct dirent *e;
    while (d && !handle && (e = readdir(d)))
        if (!strncmp(e->d_name, file, len) && e->d_name[len] == '.')
            handle = try_library(dir, e->d_name);
    if (d)
        closedir(d);
    return handle;
}

static void *open_library(VirtualMachine *vm, const char *name) {
    if (strchr(name, '/'))
        return dlopen(name, RTLD_LAZY);
    char file[NAME_MAX + 1];
#ifdef __APPLE__
    bool whole = strstr(name, ".dylib");
    snprintf(file, sizeof file, whole ? "%s" : "lib%s.dylib", name);
#else
    bool whole = strstr(name, ".so");
    snprintf(file, sizeof file, whole ? "%s" : "lib%s.so", name);
#endif
    StringArray *dirs = &vm->compiler.library_dirs;
    for (int i = 0; i < dirs->len; i++) {
        void *handle = try_library(dirs->data[i], file);
#ifndef __APPLE__
        if (!handle && !whole)
            handle = try_versions(dirs->data[i], file);
#else
        (void)try_versions;
#endif
        if (handle)
            return handle;
    }
    return dlopen(file, RTLD_LAZY);
}
#endif

int cc_link_library(VirtualMachine *vm, const char *name) {
    if (!vm || !name)
        return -1;
#ifdef _WIN32
    return -1;
#else
    void *handle = open_library(vm, name);
    if (!handle)
        return -1;
    for (int i = 0; i < vm->compiler.linked_libs_count; i++)
        if (vm->compiler.linked_libs[i] == handle)
            return 0;
    void **grown =
        realloc(vm->compiler.linked_libs,
                (size_t)(vm->compiler.linked_libs_count + 1) * sizeof *grown);
    if (!grown)
        return -1;
    vm->compiler.linked_libs = grown;
    grown[vm->compiler.linked_libs_count++] = handle;
    vm->compiler.rebind_externs             = true;
    return 0;
#endif
}

static void *linked_symbol(VirtualMachine *vm, const char *name) {
#ifndef _WIN32
    // dlsym also searches what a library depends on. libc's functions, such as
    // exit, must come from cccc's own headers.
    void *libc = libc_handle();
    if (libc && dlsym(libc, name))
        return NULL;
    for (int i = 0; i < vm->compiler.linked_libs_count; i++) {
        void *sym = dlsym(vm->compiler.linked_libs[i], name);
        if (sym)
            return sym;
    }
#endif
    return NULL;
}

CcLinkState cc_link_state(VirtualMachine *vm) {
    return (CcLinkState){.pragma_libs = vm->compiler.pragma_link_libs.len,
                         .opened_libs = vm->compiler.opened_link_libs,
                         .linked_libs = vm->compiler.linked_libs_count,
                         .functions   = vm->compiler.ffi_count,
                         .data        = vm->compiler.cdata_count,
                         .data_relocs = vm->compiler.cdata_reloc_count,
                         .rebind      = vm->compiler.rebind_externs};
}

void cc_link_restore(VirtualMachine *vm, CcLinkState saved) {
    StringArray *libs = &vm->compiler.pragma_link_libs;
    while (libs->len > saved.pragma_libs)
        free(libs->data[--libs->len]);
    while (vm->compiler.ffi_count > saved.functions)
        free(vm->compiler.ffi_table[--vm->compiler.ffi_count].name);
    while (vm->compiler.cdata_count > saved.data) {
        HostData *hd = &vm->compiler.cdata_table[--vm->compiler.cdata_count];
        if (hd->init) {
            free(hd->addr);
            free(hd->init);
        }
        free(hd->name);
    }
    vm->compiler.opened_link_libs  = saved.opened_libs;
    vm->compiler.linked_libs_count = saved.linked_libs;
    vm->compiler.cdata_reloc_count = saved.data_relocs;
    vm->compiler.rebind_externs    = saved.rebind;
}

void cc_link_program(VirtualMachine *vm, Obj *prog) {
    StringArray *libs = &vm->compiler.pragma_link_libs;
    while (vm->compiler.opened_link_libs < libs->len) {
        const char *name = libs->data[vm->compiler.opened_link_libs];
        if (strcmp(name, "c") && cc_link_library(vm, name) != 0)
            error_vm(vm, "cannot load library '%s'", name);
        vm->compiler.opened_link_libs++;
    }
    if (vm->compiler.rebind_externs || !vm->has_program)
        cc_bind_externs(vm, prog, NULL);
    vm->compiler.rebind_externs = false;
}

// FFI slot of the extern function `fn`, bound now to its symbol in a linked
// library, or in libc when `#pragma cccc link("c")` is in effect, or -1.
// Comptime code runs before a -l library loads, so it binds the symbols it
// calls here.
int cc_bind_extern(VirtualMachine *vm, Obj *fn) {
    int idx = ffi_index_for_obj(vm, fn);
    if (idx >= 0)
        return idx;
#ifdef _WIN32
    return -1;
#else
    const char *name = obj_external_name(fn);
    if (!fn->is_function || (obj_fn(fn)->body && !fn->is_gnu_inline) || !name ||
        cc_is_vm_intrinsic(name))
        return -1;
    void *libc = links_libc(vm) ? libc_handle() : NULL;
    void *sym  = libc ? dlsym(libc, name) : NULL;
    // Library functions of a header's link("c"); an explicit -lc is the
    // program's own request.
    int hidden = sym && !vm->compiler.libc_requested;
    if (!sym)
        sym = linked_symbol(vm, symbol_name(fn));
    if (!sym)
        return -1;
    int   nargs = 0;
    for (Type *p = fn->ty->params; p; p = p->next)
        nargs++;
    Type *ret    = fn->ty->return_ty;
    int   double_ret = ret->kind == TY_FLOAT ? 2 : is_flonum(ret);
    vm->compiler.registering_stdlib += hidden;
    if (hidden && cc_register_exit_function(vm, name)) {
        vm->compiler.registering_stdlib -= hidden;
        return vm->compiler.ffi_count - 1;
    }
    if (fn->ty->is_variadic)
        cc_register_variadic_cfunc(vm, name, sym, nargs, double_ret);
    else
        cc_register_cfunc(vm, name, sym, nargs, double_ret);
    vm->compiler.registering_stdlib -= hidden;
    // Host code like any linked library's: by-value arguments are described
    // and the GIL is released around the call.
    ForeignFunc *ff = &vm->compiler.ffi_table[vm->compiler.ffi_count - 1];
    ff->is_dynamic_placeholder = 1;
    ff->verdict.owner          = CC_NATIVE_LIBRARY;
    return vm->compiler.ffi_count - 1;
#endif
}

// Names of the functions `prog` defines for all of its files. A GNU inline-only
// body serves its own file; the others call the library's.
void cc_external_definitions(HashMap *names, Obj *prog) {
    for (Obj *obj = prog; obj; obj = obj->next)
        if (obj->is_function && !obj->is_static && !obj->is_gnu_inline &&
            (obj->is_definition || obj_fn(obj)->body))
            hashmap_put_borrowed(names, obj->name, (void *)1);
}

// Binds what the objects of `prog` before `stop` leave undefined (functions
// and data) to the symbols of the linked libraries, and of libc for `#pragma
// cccc link("c")`. A name they lack stays undefined, so it fails at its use like
// any other undefined name.
void cc_bind_externs(VirtualMachine *vm, Obj *prog, Obj *stop) {
#ifndef _WIN32
    if (!links_libc(vm) && !vm->compiler.linked_libs_count)
        return;
    // A name the program defines, even one a comptime function generated, is
    // not libc's.
    HashMap defined = {};
    cc_external_definitions(&defined, prog);
    for (Obj *obj = prog; obj && obj != stop; obj = obj->next) {
        if (obj->is_function) {
            bool declared = !obj_fn(obj)->body && !obj->is_definition;
            if ((declared || obj->is_gnu_inline) &&
                !hashmap_get(&defined, obj->name))
                cc_bind_extern(vm, obj);
            continue;
        }
        const char *name = symbol_name(obj);
        if (!name || obj->is_static || obj->is_tls || obj->is_definition ||
            obj->is_tentative || obj->init_data)
            continue;
        void *libc   = links_libc(vm) ? libc_handle() : NULL;
        void *addr   = libc ? dlsym(libc, name) : NULL;
        int   hidden = addr && !vm->compiler.libc_requested;
        if (!addr)
            addr = linked_symbol(vm, name);
        HostData *known = find_cdata(vm, name);
        if (addr && (!known || (vm->compiler.libc_requested && known->is_stdlib))) {
            vm->compiler.registering_stdlib += hidden;
            HostData *hd = new_cdata(vm, name);
            vm->compiler.registering_stdlib -= hidden;
            hd->placeholder = true;
            hd->addr        = addr;
        }
    }
    hashmap_deinit_borrowed(&defined);
#else
    (void)vm;
    (void)prog;
    (void)stop;
#endif
}

// Load standard library (for backward compatibility)
// This function is kept for programs that don't use #include,
// or want all stdlib functions available regardless of includes
void cc_load_stdlib(VirtualMachine *vm) {
    // Register all standard library functions regardless of includes
    vm->compiler.registering_stdlib++;
    register_complex_functions(vm);
    register_ctype_functions(vm);
    register_fenv_functions(vm);
    register_locale_functions(vm);
    register_math_functions(vm);
    register_errno_functions(vm);
    register_threads_functions(vm);
    register_signal_functions(vm);
    register_stdio_functions(vm);
    register_stdlib_functions(vm);
    register_string_functions(vm);
    register_time_functions(vm);
    register_wide_functions(vm);
    vm->compiler.registering_stdlib--;
    register_wide_bitint_functions(vm);

    // Mark all headers as included
    for (int i = 0;; i++) {
        const char *h = get_std_header_name(i);
        if (!h)
            break;
        hashmap_put(&vm->compiler.included_headers, h, (void *)1);
    }
}

// A live session's own frames occupy the stack, so comptime code runs on top
// of them with the debugger left out of it.
typedef struct {
    FReg     fregs[NUM_REGS];
    uint32_t flags;
    int      attached;
} LiveStackSave;

static void live_stack_enter(VirtualMachine *vm, LiveStackSave *s) {
    memcpy(s->fregs, vm->fregs, sizeof(s->fregs));
    s->flags                   = vm->flags;
    s->attached                = vm->dbg.debugger_attached;
    vm->flags                 &= ~CCCC_ENABLE_DEBUGGER;
    vm->dbg.debugger_attached  = 0;
    vm->dbg.cond_depth++;
}

static void live_stack_leave(VirtualMachine *vm, const LiveStackSave *s) {
    memcpy(vm->fregs, s->fregs, sizeof(s->fregs));
    vm->flags                 = s->flags;
    vm->dbg.debugger_attached = s->attached;
    vm->dbg.cond_depth--;
}

// Comptime code runs under a known rounding mode and leaves no new FP
// exception flags behind. Only the rounding mode round-trips: restoring the
// whole fenv_t would bring back flags the host had already dirtied (a host
// strtold() in the tokenizer sets FE_UNDERFLOW on some platforms). cc_run()
// gives the guest program its own clean start.
static void fenv_barrier_begin(int *saved_round) {
    *saved_round = fegetround();
    fesetround(FE_TONEAREST);
    feclearexcept(FE_ALL_EXCEPT);
}
static void fenv_barrier_end(int saved_round) {
    feclearexcept(FE_ALL_EXCEPT);
    fesetround(saved_round);
}

static _Thread_local CcNestedCall *cccc_nested_calls;

// Comptime code in a host's program: how it ends is the compile's to report,
// not the host's or the outer call's.
static int eval_for_host(VirtualMachine *vm) {
    CcNestedCall call = {.vm = vm, .outer = cccc_nested_calls};
    cccc_catch_faults();
    cccc_nested_calls = &call;
    int rc            = vm_eval(vm);
    cccc_nested_calls = call.outer;
    if (!call.exited && !call.interrupted)
        return rc;
    cccc_thread_exit_end();
    Token *tok = vm->compiler.comptime.macro_call_tok;
    if (!tok)
        error_vm(vm, call.exited ? "comptime code ended the program"
                                 : "comptime code was interrupted");
    error_tok(vm, tok, call.exited ? "comptime code ended the program"
                                   : "comptime code was interrupted");
}

static int run_comptime(VirtualMachine *vm, Pc entry, CcRunSetup setup,
                        void *setup_data, long long *ret, bool *failed) {
    // A compile-time run holds no GIL; a thread the comptime code starts
    // hands it back and forth. Everything below is the running thread's.
    bool took_gil = !cccc_gil_held(vm);
    if (took_gil)
        cccc_gil_acquire(vm);
    Pc         saved_pc = vm->pc;
    long long *saved_sp = vm->sp;
    long long *saved_bp = vm->bp;
    long long  saved_regs[NUM_REGS];
    memcpy(saved_regs, vm->regs, sizeof(saved_regs));
    Obj   *saved_current_fn  = vm->compiler.current_fn;
    // Saved and restored around each GIL handoff, so a program thread that
    // runs while comptime code blocks keeps its own copy.
    char  *saved_tls_seg     = vm->current_tls_seg;
    size_t saved_tls_size    = vm->current_tls_size;
    tls_sync(vm, &vm->ct_tls_seg, &vm->ct_tls_live_size, vm->ct_tls_template,
             vm->ct_tls_template_size);
    vm->current_tls_seg      = vm->ct_tls_seg;
    vm->current_tls_size     = vm->ct_tls_live_size;

    bool          live             = vm->compiler.comptime.comptime_on_live_stack;
    LiveStackSave live_save;
    FReg          saved_fregs[NUM_REGS];
    // A builtin that comptime code called can run more of it, on top.
    bool nested = !live && vm->comptime_depth > 0;
    if (live)
        live_stack_enter(vm, &live_save);
    else if (nested)
        memcpy(saved_fregs, vm->fregs, sizeof(saved_fregs));
    else {
        vm->sp = vm->initial_sp;
        vm->bp = vm->initial_bp;
    }
    long long *base_sp = vm->sp;
    if (setup)
        setup(vm, setup_data);
    *(--vm->sp)     = 0; // sentinel return address
    vm->pc          = entry;

    int saved_debug = vm->debug_vm;
    vm->debug_vm    = 0;
    int fenv_saved_round;
    fenv_barrier_begin(&fenv_saved_round);
    cccc_reset_run_state(vm);
    vm->runtime_fault      = false; // no stale fault from an earlier vm_eval
    vm->runtime_fault_op   = NULL;
    bool saved_in_comptime = vm->vm_profile_in_comptime;
    vm->vm_profile_in_comptime = vm->vm_profile_comptime != NULL;
    int saved_frames_base      = vm->comptime_frames.base;
    vm->comptime_frames.base   = vm->comptime_frames.len;
    int level = __atomic_add_fetch(&vm->comptime_depth, 1, __ATOMIC_RELAXED);

    // A builtin's compile error longjmps out of the comptime code. The program
    // may be paused below it, so put everything back first.
    CcUnwindPoint unwind;
    cccc_unwind_point_save(vm, &unwind);
    CcNativeCall    native = cccc_native;
    jmp_buf        *outer  = vm->error_jmp_buf;
    CcNestedCall   *calls  = cccc_nested_calls;
    // cc_interrupt reaches a host's comptime code, which can loop forever.
    VirtualMachine *interruptible =
        vm->embedded ? cccc_interruptible_begin(vm) : NULL;
    jmp_buf         jb;
    volatile int    eval_rc = 0;
    *failed                 = false;
    if (!outer) {
        eval_rc = vm_eval(vm);
    } else if (setjmp(jb) == 0) {
        vm->error_jmp_buf = &jb;
        eval_rc           = vm->embedded ? eval_for_host(vm) : vm_eval(vm);
    } else {
        *failed = true;
        unwind_point_restore_chains(&unwind);
        cccc_native       = native;
        cccc_nested_calls = calls;
        heap_marks_truncate_to(vm, base_sp);
    }
    vm->error_jmp_buf = outer;
    if (vm->embedded)
        cccc_interruptible_end(vm, interruptible);
    if (cccc_thread_take_fault())
        eval_rc = -1;
    // A thread of this run (or an outer one) failed; a fault it hit is the
    // caller's to report.
    int failed_level = vm->comptime_failed_level;
    if (failed_level && failed_level <= level) {
        if (failed_level == level)
            vm->comptime_failed_level = 0;
        if (!vm->runtime_fault)
            *failed = true;
    }
    cccc_thrd_end_comptime(vm, level);
    __atomic_sub_fetch(&vm->comptime_depth, 1, __ATOMIC_RELAXED);
    vm->comptime_frames.len    = vm->comptime_frames.base;
    vm->comptime_frames.base   = saved_frames_base;
    vm->vm_profile_in_comptime = saved_in_comptime;
    fenv_barrier_end(fenv_saved_round);
    vm->debug_vm = saved_debug;

    if (ret)
        *ret = vm->regs[REG_A0];

    vm->pc = saved_pc;
    vm->sp = saved_sp;
    vm->bp = saved_bp;
    memcpy(vm->regs, saved_regs, sizeof(saved_regs));
    if (live)
        live_stack_leave(vm, &live_save);
    else if (nested)
        memcpy(vm->fregs, saved_fregs, sizeof(saved_fregs));
    vm->compiler.current_fn = saved_current_fn;
    vm->current_tls_seg     = saved_tls_seg;
    vm->current_tls_size    = saved_tls_size;
    if (took_gil)
        cccc_gil_release_to(vm, 0);
    // A thread's error was reported but nothing is set up to unwind to.
    if (*failed && !outer)
        exit(1);
    return eval_rc;
}

typedef struct {
    VirtualMachine *vm;
    Pc              entry;
    CcRunSetup      setup;
    void           *setup_data;
    long long      *ret;
    bool           *failed;
    int             rc;
} ComptimeJob;

static void comptime_job(void *p) {
    ComptimeJob *j = p;
    j->rc = run_comptime(j->vm, j->entry, j->setup, j->setup_data, j->ret,
                         j->failed);
}

int cc_run_comptime(VirtualMachine *vm, Pc entry, CcRunSetup setup,
                    void *setup_data, long long *ret, bool *failed) {
    ComptimeJob job = {vm, entry, setup, setup_data, ret, failed, 0};
    if (!cc_on_gil_thread(vm, comptime_job, &job))
        comptime_job(&job);
    return job.rc;
}

static void read_run_result(VirtualMachine *vm, CcRunResult *result) {
    result->ival        = vm->regs[REG_A0];
    result->fval        = cccc_freg_get_f64(vm, FREG_A0);
    result->returned    = vm->pc == CCCC_INVALID_PC && !cccc_thread_faulted();
    result->fault       = vm->runtime_fault;
    result->fault_op    = vm->runtime_fault_op;
    result->fault_pc    = vm->runtime_fault_pc;
    result->host_signal = vm->dbg.host_fault_signal;
    // The struct is in a buffer all threads share.
    if (result->struct_out && result->returned && !result->fault &&
        result->ival)
        memcpy(result->struct_out, (void *)result->ival, result->struct_size);
}

// Shared by cc_run_at (main-style argc/argv entry point) and cc_run_at1
// (single register-argument entry point, used to drain TSS/pthread-key
// destructors when pthread_exit is called on the main thread).
// Everything from GIL acquire through vm_eval/teardown is common "run a
// complete top-level VM execution cycle" setup; only how the two argument
// registers are populated differs between the two callers.
static int cc_run_at_regs(VirtualMachine *vm, Pc entry, long long a0,
                          long long a1, const CcArgs *args,
                          CcRunResult *result) {
    if (!vm || !vm->text_seg) {
        error("VM not initialized - call cc_compile first");
    }
    cccc_thread_exit_end();
    __atomic_store_n(&cc_running_vm, vm, __ATOMIC_RELAXED);
    cccc_gil_acquire_for_host(vm);
    if (vm->gil_depth == 1)
        cccc_thrd_main_reclaim(vm);
    vm->dbg.host_fault_signal = 0;
    vm->dbg.step.kind         = DBG_STEP_NONE;
    // clear the previous run's fault marker so each cc_run_at cycle
    // starts clean -- otherwise a fault from an earlier call (e.g. a prior
    // test) could be misattributed to this one.
    vm->runtime_fault    = false;
    vm->runtime_fault_op = NULL;
    vm->runtime_fault_pc = 0;

    vm->pc               = entry;

    // Setup stack — use poolsize_max so sp/bp sit at top of full reservation
    {
        size_t reserved_stack = (size_t)vm->poolsize_max * sizeof(long long);
        size_t initial_stack  = (size_t)vm->poolsize * sizeof(long long);
        vm->sp         = (long long *)((char *)vm->stack_seg + reserved_stack);
        vm->bp         = vm->sp; // Initialize base pointer to top of stack
        vm->stack_base = (long long *)((char *)vm->stack_seg + reserved_stack -
                                       initial_stack);
    }

    // exit() starts a run on the stack main was still using.
    cc_debug_frames_ended(vm, vm->sp, false);

    // Save initial stack/base pointers for exit detection in vm_eval
    vm->initial_sp = vm->sp;
    vm->initial_bp = vm->bp;

    // a fresh top-level call means a fresh guest call stack, but a
    // *previous* call can leave heap marks behind: a host-level longjmp out of
    // a failed __builtin_assert skips every abandoned frame's LEV3, so their
    // heap_marks entries (and the VLA/alloca storage they were tracking) are
    // never retired. vm->bp already sits at this fresh call's initial
    // (shallowest) value from the stack setup above, so every leftover
    // entry -- belonging exclusively to frames deeper than that -- gets
    // reclaimed by the same heap_marks_truncate_to LONGJMP already uses,
    // sweeping both VLA and bare-alloca storage since whole frames are
    // being discarded, not just one block.
    heap_marks_truncate_to(vm, vm->bp);
    cc_safety_frames_unwind(vm, vm->bp); // likewise after a runtime error

    cc_tls_sync(vm);
    // An abandoned thread can have left its own.
    vm->current_tls_seg  = vm->main_tls_seg;
    vm->current_tls_size = vm->tls_live_size;
    cc_debug_refresh_watchpoints(vm);

    // Pass the entry's argument(s) via integer argument registers (ENT3 spills
    // these to the stack frame at bp[-1]/bp[-2], matching the register-based
    // calling convention).
    vm->regs[REG_A0] = a0;
    vm->regs[REG_A1] = a1;
    if (args) {
        for (int i = 0; i < args->nints; i++)
            vm->regs[REG_A0 + i] = args->ints[i];
        for (int i = 0; i < args->nflts; i++) {
            if (args->f32[i])
                cccc_freg_set_f32(vm, FREG_A0 + i, (float)args->flts[i]);
            else
                cccc_freg_set_f64(vm, FREG_A0 + i, args->flts[i]);
        }
        for (int i = args->nstack - 1; i >= 0; i--)
            *--vm->sp = args->stack[i];
    }

    // Push a sentinel return address (0) so LEV can detect when main returns.
    // Stack layout before main's ENT:  [ret=0] ← sp
    // ENT will push old_bp and set bp=sp; ret_addr sits at bp[+1] after ENT.
    *--vm->sp = 0;

    // Constructors, exit handlers and cc_call run without the first stop.
    bool stop_first = (vm->flags & CCCC_ENABLE_DEBUGGER) &&
                      !vm->dbg.crash_debug_auto && entry == vm->text_seg[0];
    int  rc         = stop_first ? cc_debug_run(vm) : vm_eval(vm);
    cc_debug_frames_ended(vm, vm->initial_sp, false);
    if (rc == CCCC_HOST_SIGNAL_RC && vm->dbg.host_fault_signal > 0)
        rc = 128 + vm->dbg.host_fault_signal;
    if (result)
        read_run_result(vm, result);
    bool stopped = vm->pc != CCCC_INVALID_PC;
    if (cccc_thread_take_fault()) {
        rc      = -1;
        stopped = true;
    }
    vm->run_faulted |= stopped && vm->run_started;
    // A worker may run before the next top-level run starts.
    if (vm->gil_depth == 1)
        cccc_thrd_main_unwinding(vm);
    cccc_gil_release(vm);
    __atomic_store_n(&cc_running_vm, NULL, __ATOMIC_RELAXED);
    return rc;
}

int cc_run_at(VirtualMachine *vm, Pc entry, int argc, char **argv) {
    return cc_run_at_regs(vm, entry, argc, (long long)argv, NULL, NULL);
}

int cc_run_at_result(VirtualMachine *vm, Pc entry, int argc, char **argv,
                     CcRunResult *result) {
    return cc_run_at_regs(vm, entry, argc, (long long)argv, NULL, result);
}

// Runs `entry` with a single pointer argument in REG_A0 (matching a
// void (*)(void *) signature) -- used to invoke TSS/pthread-key destructors
// from cccc_thrd_finish_main (src/stdlib/threads.c) when
// pthread_exit() is called ON THE MAIN THREAD. That path runs after
// cc_run_at(main) has already returned -- the GIL is released and there is
// no live vm_eval on the C stack, so cccc_call_guest_callback's nested-
// reentry mechanism does not apply (same reasoning as cc_run_atexit_entries
// just below).
int cc_run_at1(VirtualMachine *vm, Pc entry, void *arg) {
    return cc_run_at_regs(vm, entry, (long long)arg, 0, NULL, NULL);
}

// Synchronously invoke a guest function-pointer value from host C code that
// is already mid-vm_eval on this thread with the GIL held (see the doc
// comment in internal.h). Two cases, matching how a bare function-name
// expression can evaluate (codegen.c's third patch pass):
//
//   - An FFI token (fn_value <= CCCC_FFI_TOKEN_BASE): the "callback" is
//     itself an already-registered host function taken as a value (e.g.
//     qsort(a, n, sz, alphasort)). No VM reentry needed -- call the real
//     host function pointer directly via the existing FFI call path.
//
//   - A byte offset (any other value): a real guest bytecode function.
//     Reentering vm_eval on the same C stack is safe because op_LEV3_fn
//     recognizes a `0` return-address sentinel as "stop here" (the same
//     mechanism cc_debug_run_wrapper in debug.c already
//     relies on for zero-argument condition wrappers).
//     cccc_call_guest_function places the arguments as a guest call does and
//     restores every piece of state a nested call could disturb.
int cccc_call_guest_callback(VirtualMachine *vm, long long fn_value,
                             const long long *args, int nargs,
                             long long *out_ival) {
    if (!vm || nargs < 0 || nargs > 8)
        return -1;

    if (fn_value <= CCCC_FFI_TOKEN_BASE) {
        int ffi_idx = (int)(CCCC_FFI_TOKEN_BASE - fn_value);
        if (ffi_idx < 0 || ffi_idx >= vm->compiler.ffi_count)
            return -1;
        ForeignFunc *ff = &vm->compiler.ffi_table[ffi_idx];
        long long    argbuf[8];
        for (int i = 0; i < nargs; i++)
            argbuf[i] = args[i];
        if (cccc_call_native_function(vm, ff->func_ptr, ff->name, argbuf, nargs,
                                      0, 0, 0, 0, ff->is_variadic,
                                      ff->num_fixed_args, NULL, false,
                                      &ff->verdict) != 0)
            return -1;
        *out_ival = vm->regs[REG_A0];
        return 0;
    }

    cccc_msan_unpoison_callback_args(args, nargs);
    CcArgs a = {.nints = nargs};
    for (int i = 0; i < nargs; i++)
        a.ints[i] = args[i];
    double fval;
    return cccc_call_guest_function(vm, fn_value, &a, out_ival, &fval);
}

// A callback faulted and the VM is back at the host call. Stops in the debugger
// there when it is attached to crashes, and otherwise unwinds the thread.
static __attribute__((noinline, cold)) int
callback_fault(VirtualMachine *vm, long long *out_ival, double *out_fval) {
    *out_ival = 0;
    *out_fval = 0;
    if (vm_fault_trap(vm))
        return 0;
    cccc_thread_fault_begin();
    vm->pc = CCCC_INVALID_PC;
    return -1;
}

int cccc_call_guest_function(VirtualMachine *vm, long long fn_value,
                             const CcArgs *a, long long *out_ival,
                             double *out_fval) {
    Pc entry = cc_guest_fn_entry(vm, fn_value);
    if (entry == 0 || entry == CCCC_INVALID_PC || entry > vm->text_ptr)
        return -1;

    // The thread is ending: report a clean return so the caller (qsort)
    // carries on without a spurious fault, and keep the thread
    // unwinding.
    if (cccc_thread_exiting()) {
        *out_ival = 0;
        *out_fval = 0;
        vm->pc    = CCCC_INVALID_PC;
        return cccc_thread_faulted() ? -1 : 0;
    }

    long long saved_regs[NUM_REGS];
    FReg      saved_fregs[NUM_REGS];
    memcpy(saved_regs, vm->regs, sizeof(saved_regs));
    memcpy(saved_fregs, vm->fregs, sizeof(saved_fregs));
    Pc         saved_pc                    = vm->pc;
    long long *saved_bp                    = vm->bp;
    long long *saved_sp                    = vm->sp;
    uint32_t   saved_flags                 = vm->flags;

    if (check_stack_overflow(vm, 1 + a->nstack)) {
        cccc_vm_note_fault(vm, "callback");
        return callback_fault(vm, out_ival, out_fval);
    }

    CcCallbackFrame frame = {.previous = t_callback_frame,
                             .floor_bp = saved_bp,
                             .landing  = cccc_eval_landing_current()};
    cccc_unwind_point_save(vm, &frame.unwind);
    t_callback_frame          = &frame;

    // On only to catch a crash, the debugger would slow a sort down for
    // nothing: a fault stops at the host call instead.
    const DebuggerState *d = &vm->dbg;
    if (d->crash_debug_auto && !d->num_breakpoints && !d->num_watchpoints &&
        !d->step.kind)
        vm->flags &= ~CCCC_ENABLE_DEBUGGER;

    for (int i = 0; i < a->nints; i++)
        vm->regs[REG_A0 + i] = a->ints[i];
    for (int i = 0; i < a->nflts; i++) {
        if (a->f32[i])
            cccc_freg_set_f32(vm, FREG_A0 + i, (float)a->flts[i]);
        else
            cccc_freg_set_f64(vm, FREG_A0 + i, a->flts[i]);
    }
    for (int i = a->nstack - 1; i >= 0; i--)
        *--vm->sp = a->stack[i];

    *--vm->sp = 0; // sentinel return address, recognized by op_LEV3_fn
    long long *ret_slot = vm->sp;
    // What the library changed so far happened in the call.
    Pc call_pc     = saved_pc == CCCC_INVALID_PC ? saved_pc : saved_pc - 1;
    vm->dbg.ran_pc = call_pc;
    vm->pc              = entry;
    vm_eval(vm);
    t_callback_frame = frame.previous;
    // The library's next call reuses the frame's address: a step out of this
    // one goes on to the code around the library call.
    DbgStep *step = &vm->dbg.step;
    if (step->kind && step->stack == vm->stack_seg && step->frame <= ret_slot) {
        step->kind  = DBG_STEP_OUT;
        step->frame = ret_slot;
    }
    // Called from a host thread or a TSS destructor, no guest code goes on.
    cc_debug_frames_ended(vm, ret_slot,
                          saved_pc != 0 && saved_pc != CCCC_INVALID_PC);
    vm->dbg.ran_pc = call_pc;
    // vm_eval()'s return value is not a status code on the path taken by a
    // normal return -- when the dispatch loop's LEV handler pops the
    // sentinel return address (0) pushed above, it sets vm->pc to
    // CCCC_INVALID_PC and vm_eval propagates (int)vm->regs[REG_A0]
    // straight through as its own return value (see the `return (int)
    // vm->regs[REG_A0]` completion paths in cccc_vm_eval_dispatch,
    // src/core/vm.c). That register holds the *callback's own* return value,
    // which is legitimately negative for the extremely common case of a
    // three-way comparator (qsort/bsearch), so treating a negative vm_eval()
    // result as failure here
    // silently misreported every "a < b" comparison as a callback fault.
    // The actual, unambiguous signal for "did we return cleanly" is
    // whether vm->pc reached CCCC_INVALID_PC via that sentinel -- any
    // other value (VM_TRAP_OR_RETURN paths return without reaching the
    // sentinel) means a genuine trap.
    int       completed_cleanly = (vm->pc == CCCC_INVALID_PC);
    long long ival              = vm->regs[REG_A0];
    double    fval              = cccc_freg_get_f64(vm, FREG_A0);

    memcpy(vm->regs, saved_regs, sizeof(saved_regs));
    memcpy(vm->fregs, saved_fregs, sizeof(saved_fregs));
    vm->pc                        = saved_pc;
    vm->bp                        = saved_bp;
    vm->sp                        = saved_sp;
    vm->flags                     = saved_flags;

    // The callback ended its thread: restoring saved_pc would resume it.
    if (cccc_thread_exiting()) {
        *out_ival = 0;
        *out_fval = 0;
        vm->pc    = CCCC_INVALID_PC;
        return cccc_thread_faulted() ? -1 : 0;
    }
    if (!completed_cleanly)
        return callback_fault(vm, out_ival, out_fval);
    *out_ival = ival;
    *out_fval = fval;
    return 0;
}

// Guest threads that outlive a run can call exit at any time, so what end_run
// (stdlib.c) sets is read and written under the GIL.
static void begin_run(VirtualMachine *vm, bool host_call) {
    clear_fault_text(vm);
    cccc_gil_acquire_for_host(vm);
    vm->run_ended      = false;
    vm->run_end_status = 0;
    vm->run_faulted    = false;
    vm->run_interrupted = false;
    vm->in_host_call   = host_call;
    __atomic_store_n(&vm->exit_stops_main, 0, __ATOMIC_RELAXED);
    cccc_gil_release(vm);
}

static bool run_ended(VirtualMachine *vm) {
    cccc_gil_acquire_for_host(vm);
    bool ended = vm->run_ended;
    cccc_gil_release(vm);
    return ended;
}

// Whether exit ended the run; leaves the host thread fit for the next one.
static bool finish_run(VirtualMachine *vm) {
    bool ended = run_ended(vm);
    cccc_thread_exit_end();
    return ended;
}

// Run __attribute__((constructor))/((destructor)) functions collected by
// gen() (codegen.c), already sorted into execution order. Each is invoked as
// a complete, non-nested cc_run_at cycle — reusing the normal startup/
// teardown machinery — rather than being spliced into main's call graph.
// Globals and main's thread-locals persist across these calls, so a
// constructor's writes are visible to main() and to later destructors.
static void cc_run_init_entries(VirtualMachine *vm, CCCCInitEntry *list,
                                int count) {
    for (int i = 0; i < count && !run_ended(vm); i++)
        cc_run_at(vm, list[i].code_addr, 0, NULL);
}

// Runs those that have not run since the last reset; cc_call finds more after a
// later compile. Stops at the first constructor that faults or exits; returns
// whether one did.
static bool run_constructors(VirtualMachine *vm) {
    for (int i = 0; i < vm->compiler.ctor_count; i++) {
        if (vm->compiler.ctor_list[i].ran)
            continue;
        vm->compiler.ctor_list[i].ran = true;
        cc_run_at(vm, vm->compiler.ctor_list[i].code_addr, 0, NULL);
        if (vm->run_faulted || run_ended(vm))
            return true;
    }
    return false;
}

// Drain vm->atexit_handlers in LIFO order on normal return from main
// -- ISO C requires atexit handlers to run here too, not only on an explicit
// exit() call. Unlike wrap_exit's drain (stdlib.c), the GIL has already been
// released by the time cc_run_at(main) returns and there is no live vm_eval
// on the C stack, so cccc_call_guest_callback's nested-reentry mechanism
// does not apply here. Each handler instead gets its own complete,
// top-level cc_run_at cycle -- exactly the same mechanism already used for
// constructors/destructors just above/below this call.
static void cc_run_atexit_entries(VirtualMachine *vm) {
    // A running handler may itself call atexit() to register another one
    // (ISO C requires the newly-registered handler to also run before
    // termination, verified against real glibc behavior). Re-checking
    // vm->atexit_count on every iteration -- rather than capturing it once
    // -- means a handler pushed during the loop becomes the new top of
    // stack and runs next, exactly matching glibc's observed order.
    while (vm->atexit_count > 0 && !run_ended(vm)) {
        long long fn_value = vm->atexit_handlers[--vm->atexit_count];
        if (fn_value <= CCCC_FFI_TOKEN_BASE) {
            int ffi_idx = (int)(CCCC_FFI_TOKEN_BASE - fn_value);
            if (ffi_idx < 0 || ffi_idx >= vm->compiler.ffi_count)
                continue;
            ForeignFunc *ff = &vm->compiler.ffi_table[ffi_idx];
            bool entered = cccc_main_enter(vm);
            cccc_call_native_function(vm, ff->func_ptr, ff->name, NULL, 0, 0, 0,
                                      0, 0, ff->is_variadic,
                                      ff->num_fixed_args, NULL, false,
                                      &ff->verdict);
            cccc_main_leave(vm, entered);
            continue;
        }
        Pc entry = cc_guest_fn_entry(vm, fn_value);
        if (entry == 0 || entry == CCCC_INVALID_PC || entry > vm->text_ptr)
            continue;
        cc_run_at(vm, entry, 0, NULL);
    }
}

void cccc_reset_run_state(VirtualMachine *vm) {
    reset_cdata(vm);
}

// Whether guest code on this thread called the host function that is running.
static bool called_by_guest(VirtualMachine *vm) {
    return cccc_gil_held(vm) || cccc_host_call_current(vm);
}

static int run_program(VirtualMachine *vm, int argc, char **argv);

int cc_run(VirtualMachine *vm, int argc, char **argv) {
    VirtualMachine *outer = cccc_interruptible_begin(vm);
    int             rc    = run_program(vm, argc, argv);
    cccc_interruptible_end(vm, outer);
    return rc;
}

static int run_program(VirtualMachine *vm, int argc, char **argv) {
    if (vm->compiler.native_output)
        return -1;
    if (called_by_guest(vm)) {
        CcHostEntry host = cccc_host_enter(vm);
        cc_report_err(vm, "error: cc_run in a function that guest code called; "
                          "use cc_call\n");
        cccc_host_leave(vm, host);
        return -1;
    }
    begin_run(vm, false);
    if (vm->embedded)
        cccc_catch_faults();
    if (vm->compile_failed) {
        cc_report_err(vm, "error: the program did not compile\n");
        return -1;
    }
    if (!vm->text_seg || !vm->text_seg[0]) {
        cc_report_err(vm, "error: the program has no main() to run\n");
        return -1;
    }
    for (int i = 0; i < vm->compiler.ctor_count; i++)
        vm->compiler.ctor_list[i].ran = false;
    cccc_reset_run_state(vm);
    tls_reset(vm);

    // guarantee the guest program observes ISO C's startup contract
    // (round-to-nearest, no pending FP exceptions) regardless of what the
    // *compile* phase left in the host FP environment. This is a real,
    // independently-reproducible pre-existing issue, not something
    // introduced: tokenize.c's convert_pp_number scans every floating (and
    // decimal) literal's extent via a host strtold() call whose *value* is
    // discarded, but whose side effect isn't -- on at least one verified
    // platform (macOS/arm64), strtold("1.1", NULL) alone leaves the host's
    // FE_UNDERFLOW flag set, and nothing previously cleared it before
    // running the compiled guest program in the same process. Reproduced
    // with a plain `double x = 1.1;` global and no decimal code at all.
    // Cleared exactly once here (not inside cc_run_at, which also runs
    // constructors/main/atexit as separate top-level cycles) so a
    // constructor's own fesetround()/feraiseexcept() calls still correctly
    // persist into main() and beyond, matching real linked-C behavior.
    fesetround(FE_TONEAREST);
    feclearexcept(FE_ALL_EXCEPT);

    // gates wrap_exit's (stdlib.c) destructor drain -- see the comment
    // on run_started/dtors_drained in vm.h.
    vm->run_started   = true;
    vm->dtors_drained = false;

    int rc = run_constructors(vm)
                 ? -1
                 : cc_run_at(vm, vm->text_seg[0], argc, argv);
    bool signalled = vm->dbg.host_fault_signal > 0;
    // Before the atexit handlers: main's end as a thread comes before the
    // program's.
    cccc_thrd_finish_main(vm);
    // atexit handlers and destructors run here on normal return from main().
    // An explicit guest exit() reaches this point differently -- it drains
    // both atexit_handlers and dtor_list itself (wrap_exit, stdlib.c)
    // before ever returning to the host libc exit() call, so this function
    // is never reached again in that case. _Exit()/quick_exit()/abort() are
    // untouched: they run neither atexit handlers nor destructors, matching
    // GCC and ISO C (see docs/coverage.md). With exit_ends_run, all of them do
    // reach this point, with nothing left to run.
    cc_run_atexit_entries(vm);
    // An exit() in a destructor does not run them again.
    if (!vm->dtors_drained) {
        vm->dtors_drained = true;
        cc_run_init_entries(vm, vm->compiler.dtor_list,
                            vm->compiler.dtor_count);
    }
    if (finish_run(vm))
        rc = vm->run_end_status;
    // main's own host signal is its status already.
    return vm->run_faulted && !signalled ? -1 : rc;
}

// Ends a cc_call that exit ended.
static int call_exited(VirtualMachine *vm, long long *ret) {
    if (vm->run_interrupted)
        return CC_CALL_INTERRUPTED;
    if (ret)
        *ret = vm->run_end_status;
    return CC_CALL_EXITED;
}

// Runs `entry` on top of the frames of the guest code that called the host.
// Returns whether it came back; false after a fault, an exit, or the end of the
// thread.
static bool call_on_top(VirtualMachine *vm, Pc entry, const CcArgs *args,
                        long long *ival, double *fval) {
    static const CcArgs none;
    // Without a landing, a longjmp to a frame below the host's is a fault.
    void *landing = cccc_eval_landing_current();
    cccc_eval_landing_set(NULL);
    int rc = cccc_call_guest_function(vm, cc_pc_to_byte_offset(entry),
                                      args ? args : &none, ival, fval);
    cccc_eval_landing_set(landing);
    return rc == 0 && !cccc_thread_exiting();
}

static bool call_pending_constructors(VirtualMachine *vm) {
    for (int i = 0; i < vm->compiler.ctor_count; i++) {
        long long ival;
        double    fval;
        if (vm->compiler.ctor_list[i].ran)
            continue;
        vm->compiler.ctor_list[i].ran = true;
        if (!call_on_top(vm, vm->compiler.ctor_list[i].code_addr, NULL, &ival,
                         &fval))
            return false;
    }
    return true;
}

CcNestedCall *cccc_nested_call_current(const VirtualMachine *vm) {
    CcNestedCall *call = cccc_nested_calls;
    while (call && call->vm != vm)
        call = call->outer;
    return call;
}

// cc_call from a host function that guest code called. How this call ends does
// not end the one below it.
static int call_nested(VirtualMachine *vm, const char *name, const CcArgs *args,
                       long long *ret, double *fret) {
    Pc entry = cc_find_function_entry(vm, name);
    if (entry == CCCC_INVALID_PC || cccc_thread_exiting())
        return -1;

    bool        runtime_fault    = vm->runtime_fault;
    const char *runtime_fault_op = vm->runtime_fault_op;
    Pc          runtime_fault_pc = vm->runtime_fault_pc;
    int         host_signal      = vm->dbg.host_fault_signal;
    Pc          pc               = vm->pc;
    CcNestedCall call = {.vm = vm, .outer = cccc_nested_calls};
    cccc_nested_calls = &call;

    long long ival = 0;
    double    fval = 0;
    bool returned  = call_pending_constructors(vm) &&
                    call_on_top(vm, entry, args, &ival, &fval);
    bool faulted   = cccc_thread_faulted();
    cccc_nested_calls = call.outer;

    // pthread_exit, a cancellation and an exit on another thread end more than
    // this call.
    if (call.exited || call.interrupted || faulted || !cccc_thread_exiting()) {
        cccc_thread_exit_end();
        vm->pc = pc;
        if (!returned) {
            heap_marks_truncate_to(vm, vm->bp);
            cc_safety_frames_unwind(vm, vm->bp);
        }
    }
    if (faulted) {
        vm->runtime_fault         = runtime_fault;
        vm->runtime_fault_op      = runtime_fault_op;
        vm->runtime_fault_pc      = runtime_fault_pc;
        vm->dbg.host_fault_signal = host_signal;
    }

    if (call.interrupted)
        return CC_CALL_INTERRUPTED;
    if (call.exited) {
        if (ret)
            *ret = call.status;
        return CC_CALL_EXITED;
    }
    if (!returned)
        return -1;
    if (ret)
        *ret = ival;
    if (fret)
        *fret = fval;
    return 0;
}

CcHostEntry cccc_host_enter(VirtualMachine *vm) {
    CcHostEntry entry = {.call = cccc_host_call_current(vm)};
    if (entry.call)
        cccc_host_call_end(vm, entry.call);
    else
        entry.main = cccc_main_enter(vm);
    return entry;
}

void cccc_host_leave(VirtualMachine *vm, CcHostEntry entry) {
    if (entry.call)
        cccc_host_call_begin(vm, entry.call);
    else
        cccc_main_leave(vm, entry.main);
}

static int call_function(VirtualMachine *vm, const char *name,
                         const CcArgs *args, long long *ret, double *fret);

int cc_call(VirtualMachine *vm, const char *name, const CcArgs *args,
            long long *ret, double *fret) {
    if (!vm)
        return -1;
    VirtualMachine *outer = cccc_interruptible_begin(vm);
    int             rc    = call_function(vm, name, args, ret, fret);
    cccc_interruptible_end(vm, outer);
    return rc;
}

static int call_function(VirtualMachine *vm, const char *name,
                         const CcArgs *args, long long *ret, double *fret) {
    if (vm->compiler.native_output)
        return -1;
    if (called_by_guest(vm)) {
        if (!name || (args && (args->nints > 8 || args->nflts > 8 ||
                               args->nstack < 0)))
            return -1;
        CcHostEntry host = cccc_host_enter(vm);
        clear_fault_text(vm);
        int rc = call_nested(vm, name, args, ret, fret);
        cccc_host_leave(vm, host);
        return rc;
    }
    begin_run(vm, true);
    if (vm->embedded)
        cccc_catch_faults();
    if (vm->compile_failed || !vm->text_seg || !name ||
        (args &&
         (args->nints > 8 || args->nflts > 8 || args->nstack < 0)))
        return -1;
    Pc entry = cc_find_function_entry(vm, name);
    if (entry == CCCC_INVALID_PC)
        return -1;
    if (!vm->run_started) {
        cccc_reset_run_state(vm);
        tls_reset(vm);
        fesetround(FE_TONEAREST);
        feclearexcept(FE_ALL_EXCEPT);
        vm->run_started = true;
    }
    if (run_constructors(vm))
        return finish_run(vm) ? call_exited(vm, ret) : -1;
    CcRunResult result = {0};
    cc_run_at_regs(vm, entry, 0, 0, args, &result);
    if (finish_run(vm))
        return call_exited(vm, ret);
    if (!result.returned || result.fault)
        return -1;
    if (ret)
        *ret = result.ival;
    if (fret)
        *fret = result.fval;
    return 0;
}

#if defined(_WIN32) || defined(_WIN64)
static size_t cccc_vm_page_size(void) {
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    return (size_t)si.dwPageSize;
}

void *cccc_vm_reserve(size_t bytes) {
    void *p = VirtualAlloc(NULL, bytes, MEM_RESERVE, PAGE_NOACCESS);
    return p; // NULL on failure
}

int cccc_vm_commit(void *base, size_t off, size_t len) {
    size_t pgsz = cccc_vm_page_size();
    // Align offset down, extend length to cover full pages
    size_t aligned_off = off & ~(pgsz - 1);
    size_t aligned_end = (off + len + pgsz - 1) & ~(pgsz - 1);
    size_t aligned_len = aligned_end - aligned_off;
    void  *p = VirtualAlloc((char *)base + aligned_off, aligned_len, MEM_COMMIT,
                            PAGE_READWRITE);
    return (p == NULL) ? -1 : 0;
}

void cccc_vm_release(void *base, size_t bytes) {
    (void)bytes;
    VirtualFree(base, 0, MEM_RELEASE);
}
#else // POSIX
static size_t cccc_vm_page_size(void) {
    return (size_t)sysconf(_SC_PAGESIZE);
}

void *cccc_vm_reserve(size_t bytes) {
    void *p = mmap(NULL, bytes, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return (p == MAP_FAILED) ? NULL : p;
}

int cccc_vm_commit(void *base, size_t off, size_t len) {
    size_t pgsz = cccc_vm_page_size();
    // Align offset down, extend length to cover full pages
    size_t aligned_off = off & ~(pgsz - 1);
    size_t aligned_end = (off + len + pgsz - 1) & ~(pgsz - 1);
    size_t aligned_len = aligned_end - aligned_off;
    return mprotect((char *)base + aligned_off, aligned_len,
                    PROT_READ | PROT_WRITE);
}

void cccc_vm_release(void *base, size_t bytes) {
    munmap(base, bytes);
}
#endif

char *cccc_path_find_executable(const char *name) {
    if (!name || !*name)
        return NULL;
    if (strchr(name, '/'))
        return access(name, X_OK) == 0 ? strdup(name) : NULL;

    const char *path_env = getenv("PATH");
    if (!path_env)
        return NULL;
    char *paths = strdup(path_env);
    if (!paths)
        return NULL;

    char *saveptr = NULL;
    for (char *dir = strtok_r(paths, ":", &saveptr); dir;
         dir       = strtok_r(NULL, ":", &saveptr)) {
        size_t len       = strlen(dir) + 1 + strlen(name) + 1;
        char  *candidate = malloc(len);
        if (!candidate)
            continue;
        snprintf(candidate, len, "%s/%s", dir, name);
        if (access(candidate, X_OK) == 0) {
            free(paths);
            return candidate;
        }
        free(candidate);
    }
    free(paths);
    return NULL;
}

// Shared {cc, clang, gcc} PATH-search body for both cccc_find_native_cc()
// and cccc_find_build_cc() below -- the two only differ in which env var
// (if any) overrides the search, and the diagnostic naming that var.
static char *find_cc_via_env_or_path(const char *env_name,
                                     const char *env_val) {
    if (env_val && *env_val) {
        char *found = cccc_path_find_executable(env_val);
        if (found)
            return found;
        fprintf(stderr, "error: %s compiler '%s' not found\n", env_name,
                env_val);
        return NULL;
    }

    const char *candidates[] = {"cc", "clang", "gcc"};
    for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
        char *found = cccc_path_find_executable(candidates[i]);
        if (found)
            return found;
    }

    fprintf(stderr,
            "error: no native C compiler found (tried cc, clang, gcc)\n");
    return NULL;
}

// Selects the host compiler a native build hands its serialized C to. Reads
// CCCC_NATIVE_CC only -- unrelated to which compiler builds cccc ITSELF
// (see cccc_find_build_cc below).
char *cccc_find_native_cc(void) {
    return find_cc_via_env_or_path("CCCC_NATIVE_CC", getenv("CCCC_NATIVE_CC"));
}

// Selects the host compiler `cccc build` uses to compile/link cccc's own (or
// any build.c target's) object files. A separate env var from
// CCCC_NATIVE_CC: the two used to be conflated via a shared
// cccc_find_native_cc() call, so pointing CCCC_NATIVE_CC at a different
// compiler family to exercise a native build (e.g. Homebrew gcc-16 on macOS)
// silently retargeted the bootstrap build too, which then failed to link
// (extern-inline/linkage divergence the untouched compiler was never built
// against -- tracked as its own follow-up, not fixed here). Terminal
// fallback of effective_cc_for_target() (src/cccc/build.c) below
// t->cc_override/ctx->cross_cc (--cc=).
char *cccc_find_build_cc(void) {
    return find_cc_via_env_or_path("CCCC_BUILD_CC", getenv("CCCC_BUILD_CC"));
}

// Locate a toolchain tool (e.g. "ar") for cccc build mode. An uppercased
// CCCC_BUILD_<TOOL> env var overrides the PATH lookup (renamed from
// CCCC_NATIVE_<TOOL> -- this is already build-mode-only, so it belongs in
// the CCCC_BUILD_* family alongside CCCC_BUILD_CC, not CCCC_NATIVE_*).
char *cccc_find_native_tool(const char *tool) {
    char envname[64];
    snprintf(envname, sizeof(envname), "CCCC_BUILD_%s", tool);
    for (char *p = envname + strlen("CCCC_BUILD_"); *p; p++)
        if (*p >= 'a' && *p <= 'z')
            *p = (char)(*p - 'a' + 'A');
    const char *override = getenv(envname);
    if (override && *override) {
        char *found = cccc_path_find_executable(override);
        if (found)
            return found;
        fprintf(stderr, "error: %s tool '%s' not found\n", envname, override);
        return NULL;
    }
    char *found = cccc_path_find_executable(tool);
    if (!found)
        fprintf(stderr, "error: native tool '%s' not found in PATH\n", tool);
    return found;
}

VirtualMachine *cc_new(uint32_t flags) {
    if (flags & ~CCCC_BUILT_FLAGS) {
        fprintf(stderr, "cccc: %s is not built into this library\n",
                (flags & CCCC_ENABLE_DEBUGGER) ? "the debugger"
                                               : "VM safety checking");
        return NULL;
    }
    VirtualMachine *vm = calloc(1, sizeof *vm);
    if (!vm)
        return NULL;
    cc_init(vm, flags);
    vm->keeps_fault_text             = true;
    vm->exit_ends_run                = true;
    vm->embedded                     = true;
    vm->compiler.test.entry_optional = true;
    // Comptime code calls the library before its headers register it.
    if (vm->comptime_hooks)
        cc_load_stdlib(vm);
    return vm;
}

void cc_set_exit_ends_process(VirtualMachine *vm, bool on) {
    vm->exit_ends_run = !on;
}

void cc_free(VirtualMachine *vm) {
    if (!vm)
        return;
    cc_destroy(vm);
    free(vm);
}
