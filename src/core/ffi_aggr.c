// libffi descriptions of the slots of one native call whose host ABI differs
// from the VM's: structs, complex numbers and 128-bit integers by value, and
// long double and _Float16 values.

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

// _BitInt(65..128), which includes __int128 (the VM refuses wider ones): the host passes it in a register
// pair, which libffi describes as a 16-aligned pair of words. Linux aarch64
// libffi does not start the pair on an even register; ffi_cif_cache.c pads
// for it.
static ffi_type *int128_elems[] = {&ffi_type_uint64, &ffi_type_uint64, NULL};
ffi_type cc_ffi_int128_type = {.size      = 16,
                               .alignment = 16,
                               .type      = FFI_TYPE_STRUCT,
                               .elements  = int128_elems};

static const char *reject_message(VirtualMachine *vm, const char *what,
                                  const char *how) {
    const char *fmt = "%s cannot be %s a host function by value";
    size_t      len = strlen(fmt) + strlen(what) + strlen(how) + 1;
    char       *msg = arena_alloc(&vm->compiler.parser_arena, len);
    snprintf(msg, len, fmt, what, how);
    return msg;
}

typedef struct {
    ffi_type *type;
    FfiSlot   kind;
    const char *why; // set when the value cannot cross
} SlotDesc;

// How a value of `ty` reaches the host as an argument or a return.
static SlotDesc describe_slot(VirtualMachine *vm, Type *ty, bool is_return) {
    SlotDesc d = {.kind = FFI_SLOT_PLAIN};
    if (!ty)
        return d;
    switch (ty->kind) {
        case TY_STRUCT:
        case TY_UNION:
            d.type = aggregate_ffi_type(vm, ty, &d.why);
            d.kind = FFI_SLOT_ADDR;
            break;
        case TY_COMPLEX:
            d.kind = FFI_SLOT_ADDR;
#ifdef FFI_TARGET_HAS_COMPLEX_TYPE
            if (ty->base->kind == TY_FLOAT)
                d.type = &ffi_type_complex_float;
            else if (ty->base->kind == TY_DOUBLE)
                d.type = &ffi_type_complex_double;
            else
#endif
                d.why = "a long double _Complex";
            break;
        case TY_BITINT:
            if (ty->bit_width <= 64)
                break;
            d.kind = FFI_SLOT_ADDR;
            d.type = &cc_ffi_int128_type;
            break;
        case TY_LDOUBLE:
            d.type = &ffi_type_longdouble;
            d.kind = FFI_SLOT_LDOUBLE;
            break;
        case TY_FLOAT16:
            if (is_return) {
                d.type = &ffi_type_float;
                d.kind = FFI_SLOT_HALF;
            }
            break;
        default:
            break;
    }
    return d;
}

static const char *slot_noun(Type *ty) {
    switch (ty->kind) {
        case TY_STRUCT:
            return "a struct";
        case TY_UNION:
            return "a union";
        case TY_COMPLEX:
            return "a complex number";
        default:
            return "an __int128";
    }
}

int cc_ffi_sig_for_call(VirtualMachine *vm, Type *fn_ty, Node *args) {
    int  nargs = 0;
    bool used  = describe_slot(vm, fn_ty->return_ty, true).kind != FFI_SLOT_PLAIN;
    for (Node *a = args; a; a = a->next, nargs++)
        used |= describe_slot(vm, a->ty, false).kind != FFI_SLOT_PLAIN;
    if (!used)
        return 0;

    Arena  *arena = &vm->compiler.parser_arena;
    FfiSig *sig   = arena_alloc(arena, sizeof(*sig));
    *sig          = (FfiSig){.nargs = nargs};
    sig->args     = arena_alloc(arena, (nargs + 1) * sizeof(*sig->args));
    memset(sig->args, 0, (nargs + 1) * sizeof(*sig->args));
    sig->arg_kinds = arena_alloc(arena, nargs + 1);
    memset(sig->arg_kinds, 0, nargs + 1);

    Type    *ret = fn_ty->return_ty;
    SlotDesc rd  = describe_slot(vm, ret, true);
    sig->ret      = rd.type;
    sig->ret_kind = rd.kind;
    if (rd.kind == FFI_SLOT_ADDR && rd.type && ret->size > vm->compiler.return_buffer_size)
        rd.why = "a struct larger than the return buffer";
    if (rd.why)
        sig->reject = reject_message(vm, rd.why, "returned from");

    Type *param = fn_ty->params;
    int   i     = 0;
    for (Node *a = args; a && !sig->reject; a = a->next, i++) {
        SlotDesc ad = describe_slot(vm, a->ty, false);
        sig->int128_args |= ad.type == &cc_ffi_int128_type;
        if (!param && ad.kind == FFI_SLOT_ADDR) {
            // The variadic tail has no declared type to pass by.
            char what[64];
            snprintf(what, sizeof what, "%s through '...'", slot_noun(a->ty));
            sig->reject = reject_message(vm, what, "passed to");
        } else if (!param && ad.kind == FFI_SLOT_LDOUBLE) {
            // A variadic long double travels under the call's masks.
        } else if (ad.why) {
            sig->reject = reject_message(vm, ad.why, "passed to");
        } else {
            sig->args[i]      = ad.type;
            sig->arg_kinds[i] = ad.kind;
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
