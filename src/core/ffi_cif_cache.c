#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"

#include <assert.h>

// A cif depends only on the call's ABI shape, never on the callee, so one
// entry serves every function and call site with that shape.
typedef struct FfiCifKey {
    const FfiSig *sig;
    uint64_t      double_mask;
    uint64_t      float_mask;
    int32_t       nargs;
    int32_t       nfixed;
    int32_t       ret;
    int32_t       variadic;
} FfiCifKey;

#if defined(__aarch64__) && !defined(__APPLE__)
// AAPCS64 starts an __int128 on an even general register, which libffi does
// not do. A dummy word ahead of it fills the odd register the ABI skips; where
// libffi is right it finds the register already even and adds nothing.
static int aapcs64_gprs(const ffi_type *t, int ngrn) {
    switch (t->type) {
        case FFI_TYPE_FLOAT:
        case FFI_TYPE_DOUBLE:
        case FFI_TYPE_LONGDOUBLE:
        case FFI_TYPE_COMPLEX:
            return ngrn;
        case FFI_TYPE_STRUCT: {
            int  n    = 0;
            bool hfa  = true;
            int  kind = -1;
            for (ffi_type **e = t->elements; *e; e++, n++) {
                if (kind < 0)
                    kind = (*e)->type;
                hfa &= ((*e)->type == FFI_TYPE_FLOAT ||
                        (*e)->type == FFI_TYPE_DOUBLE) &&
                       (*e)->type == kind;
            }
            if (hfa && n >= 1 && n <= 4)
                return ngrn;
            if (t->size > 16)
                return ngrn + 1;
            int words = (int)((t->size + 7) / 8);
            return ngrn + words > 8 ? 8 : ngrn + words;
        }
        default:
            return ngrn + 1;
    }
}

// Inserts the dummy words; leaves the entry unpadded when none are needed.
static void pad_int128_args(FfiCifEntry *e, int nargs) {
    bool *pad  = calloc((size_t)nargs, 1);
    int   ngrn = 0;
    for (int i = 0; i < nargs; i++) {
        if (e->arg_types[i] == &cc_ffi_int128_type) {
            if ((ngrn & 1) && ngrn < 7) {
                pad[i] = true;
                e->npad++;
                ngrn++;
            }
            ngrn += 2;
        } else {
            ngrn = aapcs64_gprs(e->arg_types[i], ngrn);
        }
        if (ngrn > 8)
            ngrn = 8;
    }
    if (!e->npad) {
        free(pad);
        return;
    }
    ffi_type **padded = malloc((size_t)(nargs + e->npad) * sizeof(*padded));
    for (int i = 0, j = 0; i < nargs; i++) {
        if (pad[i])
            padded[j++] = &ffi_type_uint64;
        padded[j++] = e->arg_types[i];
    }
    free(e->arg_types);
    e->arg_types  = padded;
    e->pad_before = pad;
}
#endif

static FfiCifEntry *new_entry(int nargs, int nfixed, int is_variadic,
                              uint64_t double_mask, uint64_t float_mask,
                              int returns_double, int returns_float,
                              const FfiSig *sig) {
    FfiCifEntry *e = calloc(1, sizeof(*e));
    if (!e)
        return NULL;
    // Both mask bits mark a variadic long double; see the CALLF/CALLN
    // emitters in codegen_expr.c.
    uint64_t ldouble_mask = double_mask & float_mask;
    e->needs_ld_scratch   = ldouble_mask != 0;
    e->arg_types = malloc((size_t)(nargs > 0 ? nargs : 1) * sizeof(ffi_type *));
    for (int i = 0; i < nargs; i++) {
        uint64_t bit = i < 64 ? 1ULL << i : 0;
        if (sig && i < sig->nargs && sig->args[i]) {
            e->arg_types[i]      = sig->args[i];
            e->needs_ld_scratch |= sig->arg_kinds[i] == FFI_SLOT_LDOUBLE;
        } else if (ldouble_mask & bit)
            e->arg_types[i] = &ffi_type_longdouble;
        else if (float_mask & bit)
            e->arg_types[i] = &ffi_type_float;
        else if (double_mask & bit)
            e->arg_types[i] = &ffi_type_double;
        else
            e->arg_types[i] = &ffi_type_sint64;
    }
#if defined(__aarch64__) && !defined(__APPLE__)
    if (sig && sig->int128_args && nargs > 0)
        pad_int128_args(e, nargs);
#endif

    ffi_type *ret = sig && sig->ret ? sig->ret
                    : returns_float ? &ffi_type_float
                    : returns_double ? &ffi_type_double
                                     : &ffi_type_sint64;
    ffi_status status =
        is_variadic
            ? ffi_prep_cif_var(&e->cif, FFI_DEFAULT_ABI,
                               (unsigned)(nfixed + e->npad),
                               (unsigned)(nargs + e->npad), ret, e->arg_types)
            : ffi_prep_cif(&e->cif, FFI_DEFAULT_ABI,
                           (unsigned)(nargs + e->npad), ret, e->arg_types);
    if (status != FFI_OK) {
        free(e->arg_types);
        free(e->pad_before);
        free(e);
        return NULL;
    }
    return e;
}

static uint64_t key_hash(const FfiCifKey *k) {
    uint64_t h = (uint64_t)(uintptr_t)k->sig * 0x9e3779b97f4a7c15ULL;
    h ^= k->double_mask * 0xc2b2ae3d27d4eb4fULL;
    h ^= k->float_mask * 0x165667b19e3779f9ULL;
    h ^= ((uint64_t)(uint32_t)k->nargs | (uint64_t)(uint32_t)k->nfixed << 32) *
         0x27d4eb2f165667c5ULL;
    h ^= (uint64_t)(k->ret | k->variadic << 2) * 0x94d049bb133111ebULL;
    return h ^ h >> 29;
}

static bool key_eq(const FfiCifKey *a, const FfiCifKey *b) {
    return a->sig == b->sig && a->double_mask == b->double_mask &&
           a->float_mask == b->float_mask && a->nargs == b->nargs &&
           a->nfixed == b->nfixed && a->ret == b->ret &&
           a->variadic == b->variadic;
}

struct FfiCifSlot {
    FfiCifKey    key;
    FfiCifEntry *entry; // NULL marks an empty slot
};

static void cache_insert(FfiCifCache *c, const FfiCifKey *key, FfiCifEntry *e) {
    if ((c->count + 1) * 2 > c->capacity) {
        int         capacity = c->capacity ? c->capacity * 2 : 16;
        FfiCifSlot *slots    = calloc((size_t)capacity, sizeof(*slots));
        for (int i = 0; i < c->capacity; i++) {
            if (!c->slots[i].entry)
                continue;
            int j = (int)(key_hash(&c->slots[i].key) & (uint64_t)(capacity - 1));
            while (slots[j].entry)
                j = (j + 1) & (capacity - 1);
            slots[j] = c->slots[i];
        }
        free(c->slots);
        c->slots    = slots;
        c->capacity = capacity;
    }
    int i = (int)(key_hash(key) & (uint64_t)(c->capacity - 1));
    while (c->slots[i].entry)
        i = (i + 1) & (c->capacity - 1);
    c->slots[i] = (FfiCifSlot){*key, e};
    c->count++;
}

FfiCifEntry *cc_ffi_cif_get(VirtualMachine *vm, int nargs, int nfixed,
                            int is_variadic, uint64_t double_mask,
                            uint64_t float_mask, int returns_double,
                            int returns_float, const FfiSig *sig) {
    FfiCifKey key = {
        .sig         = sig,
        .double_mask = double_mask,
        .float_mask  = float_mask,
        .nargs       = nargs,
        .nfixed      = is_variadic ? nfixed : 0,
        .ret         = returns_float ? 1 : returns_double ? 2 : 0,
        .variadic    = is_variadic != 0,
    };

    FfiCifCache *c = &vm->compiler.ffi_cifs;
    if (c->capacity) {
        int i = (int)(key_hash(&key) & (uint64_t)(c->capacity - 1));
        for (; c->slots[i].entry; i = (i + 1) & (c->capacity - 1))
            if (key_eq(&c->slots[i].key, &key))
                return c->slots[i].entry;
    }
    // Inserts are unsynchronised: every caller holds the GIL.
    assert(cccc_gil_held(vm) || !vm->gil_initialized);
    FfiCifEntry *e = new_entry(nargs, nfixed, is_variadic, double_mask,
                               float_mask, returns_double, returns_float, sig);
    if (e)
        cache_insert(c, &key, e);
    else
        cc_report(vm, "error: failed to prepare a native call\n");
    return e;
}

void cc_ffi_cif_cache_free(VirtualMachine *vm) {
    FfiCifCache *c = &vm->compiler.ffi_cifs;
    for (int i = 0; i < c->capacity; i++) {
        FfiCifEntry *e = c->slots[i].entry;
        if (!e)
            continue;
        free(e->arg_types);
        free(e->pad_before);
        free(e);
    }
    free(c->slots);
    *c = (FfiCifCache){0};
}
