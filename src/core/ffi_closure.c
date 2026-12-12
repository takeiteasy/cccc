// Guest functions handed to the host as callbacks: each becomes an
// ffi_closure whose handler re-enters the VM on the calling thread.

#include "internal.h"

#include <pthread.h>

typedef struct {
    long long          fn_value;
    const FfiCallback *proto;
} ClosureKey;

// Owns its cif and argument types: the interned prototype lives in the
// parser arena, and a retired closure outlives the VM.
typedef struct GuestClosure {
    VirtualMachine      *vm;
    long long            fn_value;
    char                *passed_to; // the host function first given it
    ffi_cif              cif;
    ffi_type           **arg_types;
    ffi_closure         *closure;
    void                *code;
    struct GuestClosure *next_retired;
} GuestClosure;

static _Thread_local int t_closure_faulted;

// Closures of destroyed VMs, kept so a host library still holding one gets a
// diagnostic instead of a jump into freed memory.
static GuestClosure   *retired;
static pthread_mutex_t retired_lock = PTHREAD_MUTEX_INITIALIZER;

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

static void closure_entry(ffi_cif *cif, void *ret, void **args, void *data) {
    GuestClosure   *gc = data;
    VirtualMachine *vm = gc->vm;
    // TODO(#244): a callback on a thread that is not running the program is
    // refused; running it needs host calls to release the GIL around
    // ffi_call and the thread adopted as vm_thread_start does.
    if (cccc_current_ffi_vm() != vm || !cccc_gil_held(vm))
        refuse(gc, "from outside the running program (another thread, or "
                   "after main returned)");

    int         nargs = (int)cif->nargs;
    CcGuestArgs a     = {0};
    long long   stack[nargs > 8 ? nargs - 8 : 1];
    a.stack = stack;
    for (int i = 0; i < nargs; i++) {
        const ffi_type *t = cif->arg_types[i];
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

    long long ival = 0;
    double    fval = 0;
    if (cccc_call_guest_function(vm, gc->fn_value, &a, &ival, &fval) != 0)
        t_closure_faulted = 1;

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

static void retired_entry(ffi_cif *cif, void *ret, void **args, void *data) {
    (void)cif;
    (void)ret;
    (void)args;
    refuse(data, "after the program ended");
}

static void free_guest_closure(GuestClosure *gc) {
    if (gc->closure)
        ffi_closure_free(gc->closure);
    free(gc->arg_types);
    free(gc->passed_to);
    free(gc);
}

// TODO(#245): closures live until the VM is destroyed and are then retired, not
// freed; the memory grows with the distinct (function, prototype) pairs a
// program passes.
static void *guest_closure(VirtualMachine *vm, long long fn_value,
                           const FfiCallback *proto, const char *passed_to) {
    ClosureKey    key = {fn_value, proto};
    HashMap      *map = &vm->compiler.ffi_closures;
    GuestClosure *gc  = hashmap_get2(map, (const char *)&key, sizeof key);
    if (gc)
        return gc->code;

    gc = calloc(1, sizeof(*gc));
    if (!gc)
        return NULL;
    gc->vm        = vm;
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
    if (ffi_prep_closure_loc(gc->closure, &gc->cif, retired_entry, gc,
                             gc->code) != FFI_OK)
        return 0;
    pthread_mutex_lock(&retired_lock);
    gc->next_retired = retired;
    retired          = gc;
    pthread_mutex_unlock(&retired_lock);
    return 0;
}

void cc_ffi_closures_free(VirtualMachine *vm) {
    hashmap_foreach(&vm->compiler.ffi_closures, retire_closure, NULL);
    hashmap_deinit(&vm->compiler.ffi_closures);
    hashmap_deinit(&vm->compiler.ffi_closure_codes);
}
