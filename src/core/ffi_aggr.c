// libffi descriptions of the structs one native call passes or returns by
// value, built from the guest's layout.

#include "internal.h"

static ffi_type *aggregate_ffi_type(VirtualMachine *vm, Type *ty,
                                    const char **why);

static ffi_type *leaf_ffi_type(VirtualMachine *vm, Type *ty, const char **why) {
    switch (ty->kind) {
        case TY_STRUCT:
            return aggregate_ffi_type(vm, ty, why);
        case TY_UNION:
            *why = "a union";
            return NULL;
        case TY_BOOL:
        case TY_CHAR:
        case TY_SHORT:
        case TY_INT:
        case TY_LONG:
        case TY_ENUM:
            switch (ty->size) {
                case 1:
                    return ty->is_unsigned || ty->kind == TY_BOOL
                               ? &ffi_type_uint8
                               : &ffi_type_sint8;
                case 2:
                    return ty->is_unsigned ? &ffi_type_uint16
                                           : &ffi_type_sint16;
                case 4:
                    return ty->is_unsigned ? &ffi_type_uint32
                                           : &ffi_type_sint32;
                case 8:
                    return ty->is_unsigned ? &ffi_type_uint64
                                           : &ffi_type_sint64;
            }
            *why = "a struct with a member wider than 64 bits";
            return NULL;
        case TY_PTR:
        case TY_NULLPTR_T:
            return &ffi_type_pointer;
        case TY_FLOAT:
            return &ffi_type_float;
        case TY_DOUBLE:
            return &ffi_type_double;
        default:
            // The guest's long double, _Float16, _BitInt, _Complex and
            // decimal types have no host equivalent libffi can describe.
            *why = "a struct with a long double, _Float16, _BitInt, _Complex "
                   "or decimal member";
            return NULL;
    }
}

// The number of libffi elements a member takes: arrays are flattened.
static size_t element_count(Type *ty) {
    size_t n = 1;
    for (; ty->kind == TY_ARRAY; ty = ty->base)
        n *= ty->array_len > 0 ? (size_t)ty->array_len : 0;
    return n;
}

static ffi_type *aggregate_ffi_type(VirtualMachine *vm, Type *ty,
                                    const char **why) {
    if (ty->kind == TY_UNION) {
        *why = "a union";
        return NULL;
    }

    size_t count = 0;
    for (Member *mem = type_agg(ty)->members; mem; mem = mem->next) {
        if (mem->is_bitfield) {
            *why = "a struct with a bit-field";
            return NULL;
        }
        size_t n = element_count(mem->ty);
        if (!n) {
            *why = "a struct with a flexible or zero-length array member";
            return NULL;
        }
        count += n;
    }
    if (!count) {
        *why = "an empty struct";
        return NULL;
    }

    Arena     *arena = &vm->compiler.parser_arena;
    ffi_type **elems = arena_alloc(arena, (count + 1) * sizeof(*elems));
    size_t     k     = 0;
    for (Member *mem = type_agg(ty)->members; mem; mem = mem->next) {
        Type *leaf = mem->ty;
        while (leaf->kind == TY_ARRAY)
            leaf = leaf->base;
        ffi_type *elem = leaf_ffi_type(vm, leaf, why);
        if (!elem)
            return NULL;
        for (size_t i = element_count(mem->ty); i; i--)
            elems[k++] = elem;
    }
    elems[count] = NULL;

    ffi_type *result = arena_alloc(arena, sizeof(*result));
    *result          = (ffi_type){.type = FFI_TYPE_STRUCT, .elements = elems};

    // libffi lays the struct out by the host's rules; packed and over-aligned
    // guest layouts differ from that.
    size_t *offsets  = arena_alloc(arena, count * sizeof(*offsets));
    bool    same =
        ffi_get_struct_offsets(FFI_DEFAULT_ABI, result, offsets) == FFI_OK &&
        result->size == (size_t)ty->size &&
        result->alignment == (unsigned short)ty->align;
    k = 0;
    for (Member *mem = type_agg(ty)->members; same && mem; mem = mem->next) {
        same  = offsets[k] == (size_t)mem->offset;
        k    += element_count(mem->ty);
    }
    if (!same) {
        *why = "a packed or over-aligned struct";
        return NULL;
    }
    return result;
}

static bool is_aggregate_type(Type *ty) {
    return ty && (ty->kind == TY_STRUCT || ty->kind == TY_UNION);
}

static const char *reject_message(VirtualMachine *vm, const char *what,
                                  const char *how) {
    const char *fmt = "%s cannot be %s a host function by value";
    size_t      len = strlen(fmt) + strlen(what) + strlen(how) + 1;
    char       *msg = arena_alloc(&vm->compiler.parser_arena, len);
    snprintf(msg, len, fmt, what, how);
    return msg;
}

// TODO(#71): bare _Complex and __int128 slots still reach the host as the
// address the VM passes them by.
int cc_ffi_sig_for_call(VirtualMachine *vm, Type *fn_ty, Node *args) {
    int  nargs = 0;
    bool used  = is_aggregate_type(fn_ty->return_ty);
    for (Node *a = args; a; a = a->next, nargs++)
        used |= is_aggregate_type(a->ty);
    if (!used)
        return 0;

    Arena  *arena = &vm->compiler.parser_arena;
    FfiSig *sig   = arena_alloc(arena, sizeof(*sig));
    *sig          = (FfiSig){.nargs = nargs};
    sig->args     = arena_alloc(arena, (nargs + 1) * sizeof(*sig->args));
    memset(sig->args, 0, (nargs + 1) * sizeof(*sig->args));

    Type *ret = fn_ty->return_ty;
    if (is_aggregate_type(ret)) {
        const char *why = NULL;
        sig->ret        = aggregate_ffi_type(vm, ret, &why);
        if (sig->ret && ret->size > vm->compiler.return_buffer_size)
            why = "a struct larger than the return buffer";
        if (why)
            sig->reject = reject_message(vm, why, "returned from");
    }

    Type *param = fn_ty->params;
    int   i     = 0;
    for (Node *a = args; a && !sig->reject; a = a->next, i++) {
        if (is_aggregate_type(a->ty)) {
            const char *why = NULL;
            if (!param)
                why = "a struct through '...'";
            else
                sig->args[i] = aggregate_ffi_type(vm, a->ty, &why);
            if (why)
                sig->reject = reject_message(vm, why, "passed to");
        }
        param = param ? param->next : NULL;
    }

    if (vm->compiler.ffi_sig_count == vm->compiler.ffi_sig_capacity) {
        int capacity = vm->compiler.ffi_sig_capacity * 2 + 8;
        FfiSig **grown =
            realloc(vm->compiler.ffi_sigs, capacity * sizeof(*grown));
        if (!grown)
            error("out of memory");
        vm->compiler.ffi_sigs         = grown;
        vm->compiler.ffi_sig_capacity = capacity;
    }
    vm->compiler.ffi_sigs[vm->compiler.ffi_sig_count++] = sig;
    return vm->compiler.ffi_sig_count;
}
