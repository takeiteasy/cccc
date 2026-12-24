// Guest functions handed to the host as callbacks: each becomes an
// ffi_closure whose handler runs the function in the VM, on whichever thread
// the host calls it from.

#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"

#include <pthread.h>
#include <unistd.h>

typedef struct {
    long long          fn_value;
    const FfiCallback *proto;
} ClosureKey;

// Host threads inside a VM from outside it. Outlives the VM when teardown
// gives up on one of them. Read under closure_lock.
struct CallbackGate {
    int  running;
    bool closed;
};

// Owns its cif and argument types: the interned prototype lives in the
// parser arena, and a retired closure outlives the VM.
typedef struct GuestClosure {
    VirtualMachine      *vm; // NULL once retired; read under closure_lock
    CallbackGate        *gate;
    long long            fn_value;
    char                *passed_to; // the host function first given it
    ffi_cif              cif;
    ffi_type           **arg_types;
    ffi_closure         *closure;
    void                *code;
    struct GuestClosure *next_retired;
    pthread_t            retired_by; // the thread that destroyed the VM
} GuestClosure;

static _Thread_local int t_closure_faulted;

// Closures of destroyed VMs, kept so a host library still holding one gets a
// diagnostic instead of a jump into freed memory.
static GuestClosure   *retired;
static pthread_mutex_t closure_lock = PTHREAD_MUTEX_INITIALIZER;

static long long read_int_arg(const ffi_type *t, const void *p) {
    switch (t->type) {
        case FFI_TYPE_UINT8:
            return *(const uint8_t *)p;
        case FFI_TYPE_SINT8:
            return *(const int8_t *)p;
        case FFI_TYPE_UINT16:
            return *(const uint16_t *)p;
        case FFI_TYPE_SINT16:
            return *(const int16_t *)p;
        case FFI_TYPE_UINT32:
            return *(const uint32_t *)p;
        case FFI_TYPE_SINT32:
            return *(const int32_t *)p;
        case FFI_TYPE_POINTER:
            return (long long)(intptr_t)*(void *const *)p;
        default:
            return *(const long long *)p;
    }
}

// libffi widens an integer return narrower than a word to ffi_arg.
static void write_int_ret(const ffi_type *t, void *ret, long long v) {
    switch (t->type) {
        case FFI_TYPE_UINT8:
            *(ffi_arg *)ret = (uint8_t)v;
            break;
        case FFI_TYPE_UINT16:
            *(ffi_arg *)ret = (uint16_t)v;
            break;
        case FFI_TYPE_UINT32:
            *(ffi_arg *)ret = (uint32_t)v;
            break;
        case FFI_TYPE_SINT8:
            *(ffi_sarg *)ret = (int8_t)v;
            break;
        case FFI_TYPE_SINT16:
            *(ffi_sarg *)ret = (int16_t)v;
            break;
        case FFI_TYPE_SINT32:
            *(ffi_sarg *)ret = (int32_t)v;
            break;
        case FFI_TYPE_POINTER:
            *(void **)ret = (void *)(intptr_t)v;
            break;
        default:
            *(long long *)ret = v;
    }
}

static void refuse(const GuestClosure *gc, const char *when) {
    fprintf(stderr,
            "error: a guest function passed to '%s' was called back %s\n",
            gc->passed_to, when);
    abort();
}

// A callback on a thread that already runs the VM, or one parked in a host
// call it made, continues that thread; any other thread gets a guest thread
// of its own.
static int run_guest(VirtualMachine *vm, const GuestClosure *gc,
                     const CcArgs *a, long long *ival, double *fval) {
    long long fn_value = gc->fn_value;
    if (cccc_gil_held(vm))
        return cccc_call_guest_function(vm, fn_value, a, ival, fval);
    CcHostCall *call = cccc_host_call_current(vm);
    if (call) {
        cccc_host_call_end(vm, call);
        int rc = cccc_call_guest_function(vm, fn_value, a, ival, fval);
        cccc_host_call_begin(vm, call);
        return rc;
    }
    // A comptime host call keeps the GIL, so this thread could never take it.
    if (__atomic_load_n(&vm->comptime_depth, __ATOMIC_RELAXED))
        refuse(gc, "from another thread while compile-time code ran");
    // The fault is reported, but no guest frame on this thread can stop.
    if (cccc_thrd_call_adopted(vm, fn_value, a, ival, fval) != 0) {
        fflush(NULL);
        _exit(1);
    }
    return 0;
}

// A library thread calling back after the program ended waits forever, never
// touching the VM, and the process exits around it. The thread that ended the
// program cannot wait: it is the one exiting (a library's atexit handler).
static void after_end(const GuestClosure *gc) {
    if (pthread_equal(pthread_self(), gc->retired_by))
        refuse(gc, "after the program ended");
    for (;;)
        pause();
}

static void closure_entry(ffi_cif *cif, void *ret, void **args, void *data) {
    GuestClosure *gc = data;
    // A callback from a thread not already in the VM keeps teardown waiting;
    // the VM cannot be torn down under one that is.
    pthread_mutex_lock(&closure_lock);
    VirtualMachine *vm = gc->vm;
    bool foreign = vm && !cccc_gil_held(vm) && !cccc_host_call_current(vm);
    if (foreign)
        gc->gate->running++;
    pthread_mutex_unlock(&closure_lock);
    if (!vm)
        after_end(gc);

    int         nargs = (int)cif->nargs;
    CcArgs a     = {0};
    long long   stack[nargs > 8 ? nargs - 8 : 1];
    a.stack = stack;
    // libffi is not instrumented, so MSan has not seen it write these.
    cccc_msan_unpoison(args, nargs * sizeof *args);
    for (int i = 0; i < nargs; i++) {
        const ffi_type *t = cif->arg_types[i];
        cccc_msan_unpoison(args[i], t->size);
        if (i >= 8) {
            long long bits = 0;
            if (t->type == FFI_TYPE_FLOAT || t->type == FFI_TYPE_DOUBLE)
                memcpy(&bits, args[i], t->size);
            else
                bits = read_int_arg(t, args[i]);
            stack[a.nstack++] = bits;
        } else if (t->type == FFI_TYPE_FLOAT) {
            a.f32[a.nflts]    = true;
            a.flts[a.nflts++] = *(float *)args[i];
        } else if (t->type == FFI_TYPE_DOUBLE) {
            a.flts[a.nflts++] = *(double *)args[i];
        } else {
            a.ints[a.nints++] = read_int_arg(t, args[i]);
        }
    }

    cccc_msan_unpoison_callback_args(a.ints, a.nints);
    long long ival = 0;
    double    fval = 0;
    if (run_guest(vm, gc, &a, &ival, &fval) != 0)
        t_closure_faulted = 1;

    if (foreign)
        cc_ffi_gate_leave(gc->gate);

    switch (cif->rtype->type) {
        case FFI_TYPE_VOID:
            break;
        case FFI_TYPE_FLOAT:
            *(float *)ret = (float)fval;
            break;
        case FFI_TYPE_DOUBLE:
            *(double *)ret = fval;
            break;
        default:
            write_int_ret(cif->rtype, ret, ival);
    }
}

static void free_guest_closure(GuestClosure *gc) {
    if (gc->closure)
        ffi_closure_free(gc->closure);
    free(gc->arg_types);
    free(gc->passed_to);
    free(gc);
}

// A closure lives until the VM is destroyed and is then retired, never freed:
// a host may hold it for as long as the process runs.
static void *guest_closure(VirtualMachine *vm, long long fn_value,
                           const FfiCallback *proto, const char *passed_to) {
    ClosureKey    key = {fn_value, proto};
    HashMap      *map = &vm->compiler.ffi_closures;
    GuestClosure *gc  = hashmap_get2(map, (const char *)&key, sizeof key);
    if (gc)
        return gc->code;

    if (!vm->callback_gate && !(vm->callback_gate = calloc(1, sizeof(CallbackGate))))
        return NULL;
    gc = calloc(1, sizeof(*gc));
    if (!gc)
        return NULL;
    gc->vm        = vm;
    gc->gate      = vm->callback_gate;
    gc->fn_value  = fn_value;
    gc->passed_to = strdup(passed_to ? passed_to : "<anonymous>");
    gc->arg_types =
        malloc((size_t)(proto->nargs ? proto->nargs : 1) * sizeof(ffi_type *));
    if (!gc->passed_to || !gc->arg_types) {
        free_guest_closure(gc);
        return NULL;
    }
    memcpy(gc->arg_types, proto->args, (size_t)proto->nargs * sizeof(ffi_type *));
    gc->closure = ffi_closure_alloc(sizeof(ffi_closure), &gc->code);
    if (!gc->closure ||
        ffi_prep_cif(&gc->cif, FFI_DEFAULT_ABI, (unsigned)proto->nargs,
                     proto->ret, gc->arg_types) != FFI_OK ||
        ffi_prep_closure_loc(gc->closure, &gc->cif, closure_entry, gc,
                             gc->code) != FFI_OK) {
        free_guest_closure(gc);
        return NULL;
    }
    hashmap_put2(map, (const char *)&key, sizeof key, gc);
    hashmap_put2(&vm->compiler.ffi_closure_codes, (const char *)&gc->code,
                 sizeof gc->code, gc);
    return gc->code;
}

long long cc_ffi_closure_guest_fn(VirtualMachine *vm, long long value) {
    void         *code = (void *)(intptr_t)value;
    GuestClosure *gc   = hashmap_get2(&vm->compiler.ffi_closure_codes,
                                      (const char *)&code, sizeof code);
    return gc ? gc->fn_value : value;
}

Pc cc_guest_fn_entry(VirtualMachine *vm, long long value) {
    Pc entry = cc_byte_offset_to_pc(value);
    if (entry != CCCC_INVALID_PC && entry <= vm->text_ptr)
        return entry;
    long long fn = cc_ffi_closure_guest_fn(vm, value);
    return fn == value ? CCCC_INVALID_PC : cc_byte_offset_to_pc(fn);
}

int cc_ffi_callback_arg(VirtualMachine *vm, long long value,
                        const FfiCallback *proto, const char *passed_to,
                        void **out) {
    if (value == 0) {
        *out = NULL;
        return 0;
    }
    DynamicSymbol *sym = cccc_find_dynamic_symbol(vm, value);
    if (sym) {
        *out = sym->func_ptr;
        return 0;
    }
    if (value <= CCCC_FFI_TOKEN_BASE) {
        int idx = (int)(CCCC_FFI_TOKEN_BASE - value);
        if (idx >= 0 && idx < vm->compiler.ffi_count) {
            *out = vm->compiler.ffi_table[idx].func_ptr;
            return 0;
        }
    }
    Pc entry = cc_byte_offset_to_pc(value);
    if (entry == 0 || entry == CCCC_INVALID_PC || entry > vm->text_ptr) {
        // Already a host address, a closure among them.
        *out = (void *)(intptr_t)value;
        return 0;
    }
    const char *callee = passed_to ? passed_to : "<anonymous>";
    if (proto->reject) {
        printf("error: a guest function cannot be passed to '%s': %s\n",
               callee, proto->reject);
        return -1;
    }
    *out = guest_closure(vm, value, proto, callee);
    if (!*out) {
        printf("error: cannot make a host callback for '%s'\n", callee);
        return -1;
    }
    return 0;
}

bool cc_ffi_callback_take_fault(void) {
    bool faulted      = t_closure_faulted;
    t_closure_faulted = 0;
    return faulted;
}

static int retire_closure(char *key, int keylen, void *val, void *user_data) {
    (void)key;
    (void)keylen;
    (void)user_data;
    GuestClosure *gc = val;
    gc->vm           = NULL;
    gc->next_retired = retired;
    gc->retired_by   = pthread_self();
    retired          = gc;
    return 0;
}

CallbackGate *cc_ffi_gate_enter(VirtualMachine *vm) {
    pthread_mutex_lock(&closure_lock);
    CallbackGate *gate = vm->callback_gate;
    if (gate && !gate->closed)
        gate->running++;
    else
        gate = NULL;
    pthread_mutex_unlock(&closure_lock);
    return gate;
}

void cc_ffi_gate_leave(CallbackGate *gate) {
    pthread_mutex_lock(&closure_lock);
    gate->running--;
    pthread_mutex_unlock(&closure_lock);
}

bool cc_ffi_gate_closed(CallbackGate *gate) {
    pthread_mutex_lock(&closure_lock);
    bool closed = gate->closed;
    pthread_mutex_unlock(&closure_lock);
    return closed;
}

static bool gate_busy(CallbackGate *gate) {
    pthread_mutex_lock(&closure_lock);
    bool busy = gate->running > 0;
    pthread_mutex_unlock(&closure_lock);
    return busy;
}

// Waits a short while for host threads still inside the VM. One that stays
// blocked is given up on: the GIL stays taken, so it never runs in the VM
// again, and what it may still be using is kept.
void cc_ffi_closures_free(VirtualMachine *vm) {
    CallbackGate *gate = vm->callback_gate;
    pthread_mutex_lock(&closure_lock);
    hashmap_foreach(&vm->compiler.ffi_closures, retire_closure, NULL);
    if (gate)
        gate->closed = true;
    pthread_mutex_unlock(&closure_lock);

    if (gate) {
        int depth = cccc_gil_held(vm) ? vm->gil_depth : 0;
        cccc_gil_release_to(vm, 0);
        for (int waited = 0; waited < CCCC_ENDED_GRACE_MS && gate_busy(gate);
             waited++)
            usleep(1000);
        // A thread that took the GIL meanwhile and runs without blocking
        // would keep it.
        __atomic_store_n(&vm->teardown_stop, 1, __ATOMIC_RELEASE);
        __atomic_store_n(&_cccc_any_pending, 1, __ATOMIC_RELAXED);
        cccc_gil_acquire(vm);
        __atomic_store_n(&vm->teardown_stop, 0, __ATOMIC_RELEASE);
        if (gate_busy(gate)) {
            cccc_thrd_orphan_adopted(vm);
            vm->callbacks_orphaned = true;
        } else if (depth == 0) {
            cccc_gil_release(vm);
        }
        while (depth-- > 1)
            cccc_gil_acquire(vm);
    }

    // Clears every record's VM, which an exiting host thread reads to reach
    // the gate.
    cccc_thrd_release_adopted(vm);
    if (!vm->callbacks_orphaned)
        free(gate);
    vm->callback_gate = NULL;
    hashmap_deinit(&vm->compiler.ffi_closures);
    hashmap_deinit(&vm->compiler.ffi_closure_codes);
}
