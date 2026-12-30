#pragma once

#include "common.h"
#include "bytecode.h"

// host_signal.c: one landing pad per vm_eval call.
// Takes down the host fault handlers and eval landings of frames the calling
// thread leaves without returning through them.
void  cccc_host_signal_unwind_thread(void);
void *cccc_eval_landing_current(void);
void  cccc_eval_landing_set(void *landing);
void *cccc_run_guard_current(void);
void  cccc_run_guard_restore(void *guard);
_Noreturn void cccc_eval_landing_jump(void *landing);
void           cccc_ffi_vm_set(VirtualMachine *vm);

// The native call the thread is in; `name` is NULL while guest code runs.
typedef struct CcNativeCall {
    VirtualMachine *vm; // cccc_current_ffi_vm
    const char     *name;
    CcNativeOwner   owner;
} CcNativeCall;
extern _Thread_local CcNativeCall cccc_native;

// Marks the calling guest thread as ending (a failed Assert or pthread_exit).
// While set, cccc_call_guest_callback_ex skips new callbacks and abandons
// running ones, so the whole thread unwinds rather than just the innermost
// callback. The thread clears it once its start function has returned.
void cccc_thread_exit_begin(void);
bool cccc_thread_exiting(void);
void cccc_thread_exit_end(void);
// The same unwinding, started by a runtime error in a callback. The run then
// looks like a clean return, so whoever started it asks for the fault.
void cccc_thread_fault_begin(void);
bool cccc_thread_faulted(void);
// Ends the unwinding of a faulted callback, so that later ones run; returns
// whether there was one.
bool cccc_thread_take_fault(void);

//
// host_signal.c
//

// Takes over the fault signals of the process, once, for the VMs of cc_new.
void cccc_catch_faults(void);

//
// host_backtrace.c
//

// Memo of a pure walk over an expression tree, keyed by node. Only a walk that
// did WALK_MEMO_MIN nodes of work is recorded, so a small expression never
// touches the map while a long operator chain is walked once. Active only
// inside gen_function, which clears it.
#define WALK_MEMO_MIN 64
typedef struct {
    HashMap map;
    long    work; // nodes walked so far on this thread
} WalkMemo;
extern _Thread_local WalkMemo cg_funcall_memo, cg_fold_memo;
void *walk_memo_get(WalkMemo *m, const Node *n);
void  walk_memo_put(WalkMemo *m, const Node *n, void *val, long work_since);
void  walk_memo_begin(void);
void  walk_memo_end(void);
void  walk_memo_reset(void);

// Run fn(arg) on a 256 MB lazily committed thread stack, for deep recursion.
// An error raised inside is re-raised on the caller's stack. A call made from
// that stack runs directly.
void cc_on_large_stack(VirtualMachine *vm, void (*fn)(void *), void *arg);
// From a job on a large stack whose caller holds the VM's GIL: runs `fn` on the
// caller's thread, which waits for the job. Returns false, having run nothing,
// anywhere else. `fn` must return.
bool cc_on_gil_thread(VirtualMachine *vm, void (*fn)(void *), void *arg);

// Report "nesting too deep" at tok when the calling thread's stack is nearly
// used up. Called at the recursion points of the parser.
void cc_stack_check(VirtualMachine *vm, Token *tok);

/* Print a host C backtrace to stderr.  Safe to call from a signal handler
 * after cc_host_backtrace_init() has completed. */
void cc_host_backtrace_print(void);

//
// (the serializer's public entry point, cc_serialize_program, is declared
// in frontend.h; the internal split lives in serialize_internal.h)
//

//
// dump_ast.c
//

void cc_dump_node(FILE *f, Node *node,
                  int verbose);   // single-node dump (used by relfection.c)
const char *
cc_node_kind_name(NodeKind kind); // kind→string (used by relfection.c)
const char *
cc_type_kind_name(TypeKind kind); // kind→string (used by the serializer'sc
                                  // hard-error arms)
void cc_dump_type(FILE *f,
                  Type *ty); // C-ish type spelling (used by the REPL)

// Recursive aggregate/scalar value formatter, shared between the REPL
// and (follow-up) the debugger's inspect/print commands. Neither prints a
// "(type) " prefix or trailing newline -- callers add that themselves, since
// the debugger will want "name = value" rather than "(type) value".
//
// cc_dump_value: memory-based -- addr points directly at a live value of
// type ty (a global/RETBUF-pool/heap address the caller already validated is
// still live). This is the entry point for the debugger follow-up: it always
// has a frame/global address and a Type, never registers.
void cc_dump_value(FILE *f, VirtualMachine *vm, Type *ty, const void *addr);
// cc_dump_value_reg: REPL glue -- ty's result came back in a register pair
// (ival/fval) rather than from a known address. For TY_STRUCT/TY_UNION/
// TY_ARRAY, ival *is* the address (RETBUF pool for a returned
// struct/union, data-segment address for an array lvalue), so this
// just validates and delegates to cc_dump_value.
void cc_dump_value_reg(FILE *f, VirtualMachine *vm, Type *ty, long long ival,
                       double fval);

//
// json.c
//

void serialize_type_json(FILE *f, Type *ty, int indent);
void print_indent(FILE *f, int indent);
void print_escaped_string(FILE *f, const char *str);
