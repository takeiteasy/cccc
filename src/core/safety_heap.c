// VM safety, heap side: use-after-free and freed-block tagging, and the
// effective-type shadow behind --safety=types. Reached through the dispatch
// loop's one `op_safety` label (cc_safety_exec), like safety_stack.c.

#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"
#include "safety.h"

// ---- uaf / tagging: freed blocks held back from reuse ----

// uaf holds the most recent frees; tagging holds them all until the heap is
// full (cc_safety_reclaim).
#define QUARANTINE_BYTES ((size_t)1 << 20)

static void shadow_clear(VirtualMachine *vm, const void *p, size_t len);

static void quarantine_push(VirtualMachine *vm, void *p) {
    typeof(vm->quarantine) *q = &vm->quarantine;
    if (q->count == q->cap) {
        size_t cap  = q->cap ? q->cap * 2 : 256;
        void **nptr = malloc(cap * sizeof *nptr);
        if (!nptr)
            return;
        for (size_t i = 0; i < q->count; i++)
            nptr[i] = q->ptrs[(q->head + i) % q->cap];
        free(q->ptrs);
        q->ptrs = nptr;
        q->cap  = cap;
        q->head = 0;
    }
    q->ptrs[(q->head + q->count++) % q->cap] = p;
}

// Gives the block freed longest ago back to the heap; false when none is held.
bool cc_safety_reclaim(VirtualMachine *vm) {
    typeof(vm->quarantine) *q = &vm->quarantine;
    if (!q->count)
        return false;
    void *old = q->ptrs[q->head];
    q->head   = (q->head + 1) % q->cap;
    q->count--;
    HeapBlockInfo info;
    if (heap_alloc_find(vm->heap_alloc, old, &info))
        q->bytes -= info.size;
    heap_alloc_free(vm->heap_alloc, old);
    return true;
}

// The program released a block: give it back, or hold it as freed.
void cc_safety_release(VirtualMachine *vm, const HeapBlockInfo *info) {
    shadow_clear(vm, info->base, info->size);
    if (info->kind != ALLOC_KIND_USER ||
        !(vm->flags & (CCCC_UAF_DETECTION | CCCC_MEMORY_TAGGING))) {
        heap_alloc_free(vm->heap_alloc, info->base);
        return;
    }
    heap_alloc_set_freed(vm->heap_alloc, info->base);
    quarantine_push(vm, info->base);
    vm->quarantine.bytes += info->size;
    if (vm->flags & CCCC_MEMORY_TAGGING)
        return;
    while (vm->quarantine.bytes > QUARANTINE_BYTES && cc_safety_reclaim(vm))
        ;
}

// A frame's alloca/VLA block ends (never held back).
void cc_safety_release_frame(VirtualMachine *vm, void *p) {
    HeapBlockInfo info;
    if (vm->heap_shadow && heap_alloc_find(vm->heap_alloc, p, &info))
        shadow_clear(vm, info.base, info.size);
    heap_alloc_free(vm->heap_alloc, p);
}

void cc_safety_heap_destroy(VirtualMachine *vm) {
    free(vm->quarantine.ptrs);
    vm->quarantine.ptrs = NULL;
    free(vm->heap_shadow);
    free(vm->data_shadow);
    vm->heap_shadow = vm->data_shadow = NULL;
    hashmap_deinit(&vm->init_state);
}

// CHKP3 on a pointer into the VM heap: it must land in a live block.
int cc_safety_chkp3_heap(VirtualMachine *vm, long long ptr) {
    if (ptr < (long long)vm->heap_seg ||
        ptr >= (long long)(vm->heap_seg + vm->heap_committed))
        return 0;
    HeapBlockInfo info;
    bool          found = heap_alloc_find(vm->heap_alloc, (void *)ptr, &info);
    if (found && !info.freed)
        return 0;
    if (found && (vm->flags & CCCC_MEMORY_TAGGING)) {
        printf("\n========== TEMPORAL SAFETY VIOLATION ==========\n");
        printf("Stale pointer access detected\n");
        printf("Address:     0x%llx\n", ptr);
        printf("Block:       0x%llx, %zu bytes, freed\n",
               (long long)info.base, info.requested);
        printf("Allocated at PC offset: %lld\n", info.pc);
        printf("Current PC:  0x%llx (offset: %lld)\n", (long long)vm->pc,
               (long long)vm->pc);
        printf("================================================\n");
        return -1;
    }
    printf("\n========== USE-AFTER-FREE DETECTED ==========\n");
    if (found) {
        printf("Attempted to access freed memory\n");
        printf("Address:     0x%llx\n", ptr);
        printf("Block:       0x%llx, %zu bytes\n", (long long)info.base,
               info.requested);
        printf("Allocated at PC offset: %lld\n", info.pc);
    } else {
        printf("Attempted to access heap memory that is not allocated\n");
        printf("Address:     0x%llx\n", ptr);
    }
    printf("Current PC:  0x%llx (offset: %lld)\n", (long long)vm->pc,
           (long long)vm->pc);
    printf("============================================\n");
    return -1;
}

// ---- types: one TypeKind byte per heap and global byte ----

// The shadow bytes of [p, p+len), or NULL when the range is not wholly inside
// the heap or the globals (stack addresses are never tracked).
static unsigned char *shadow_at(VirtualMachine *vm, const void *p, size_t len,
                                bool create) {
    const char *c = p;
    if (c >= vm->heap_seg && len <= vm->heap_committed &&
        c <= vm->heap_seg + vm->heap_committed - len) {
        if (!vm->heap_shadow && create)
            vm->heap_shadow = calloc(vm->poolsize_max, 1);
        return vm->heap_shadow ? vm->heap_shadow + (c - vm->heap_seg) : NULL;
    }
    if (c >= vm->data_seg && len <= vm->data_committed &&
        c <= vm->data_seg + vm->data_committed - len) {
        if (!vm->data_shadow && create)
            vm->data_shadow = calloc(vm->poolsize_max, 1);
        return vm->data_shadow ? vm->data_shadow + (c - vm->data_seg) : NULL;
    }
    return NULL;
}

static void shadow_clear(VirtualMachine *vm, const void *p, size_t len) {
    if (!vm->heap_shadow && !vm->data_shadow)
        return;
    unsigned char *s = shadow_at(vm, p, len, false);
    if (s)
        memset(s, 0, len);
}

// A host call may write through any pointer it is given.
void cc_safety_clear_host_args(VirtualMachine *vm, const long long *args,
                               int n) {
    if (!vm->heap_shadow && !vm->data_shadow)
        return;
    for (int i = 0; i < n && i < 8; i++) {
        HeapBlockInfo info;
        if (heap_alloc_find(vm->heap_alloc, (void *)args[i], &info))
            shadow_clear(vm, info.base, info.size);
        else
            shadow_clear(vm, (void *)args[i], 256);
    }
}

static void shadow_copy(VirtualMachine *vm, void *dst, const void *src,
                        size_t len) {
    unsigned char *d = shadow_at(vm, dst, len, false);
    unsigned char *s = shadow_at(vm, src, len, false);
    if (d && s)
        memmove(d, s, len);
    else if (d)
        memset(d, 0, len);
}

// A block that moved keeps its stamps.
void cc_safety_shadow_copy(VirtualMachine *vm, void *dst, const void *src,
                           size_t len) {
    shadow_copy(vm, dst, src, len);
}

static const char *const type_names[] = {
    "void",        "bool",     "char",   "short",       "int",
    "long",        "float",    "double", "long double", "enum",
    "pointer",     "function", "array",  "vla",         "struct",
    "union",       "error",    "block",  "complex",     "nullptr_t",
    "_BitInt",     "auto",     "vector", "_Decimal32",  "_Decimal64",
    "_Decimal128", "_Float16"};

static const char *type_name(int kind) {
    return kind >= 0 && kind < (int)(sizeof type_names / sizeof *type_names)
               ? type_names[kind]
               : "unknown";
}

// CHKT3 [rs:8|mode:8] [(size<<8)|kind:i64]. A store stamps its range with the
// type it wrote, a load of a different type than every byte was stamped with
// is an error, and any range with no stamp, or mixed stamps, says nothing.
// The memcpy and memset modes carry no operands of their own: they read the
// copy's registers.
static int op_chkt3(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rs, mode;
    DECODE_RR(operands, rs, mode);
    long long imm  = cc_read_i64(vm);
    int       kind = (int)(imm & 0xFF);
    size_t    size = (size_t)(imm >> 8);

    if (!(vm->flags & CCCC_TYPE_CHECKS))
        return 0;
    if (mode == CHKT3_MODE_MCPY) {
        shadow_copy(vm, (void *)vm->regs[REG_A0], (void *)vm->regs[REG_A1],
                    (size_t)vm->regs[REG_A2]);
        return 0;
    }
    if (mode == CHKT3_MODE_MSET) {
        shadow_clear(vm, (void *)vm->regs[REG_A0], (size_t)vm->regs[REG_A2]);
        return 0;
    }
    long long ptr = vm->regs[rs];
    if (ptr == 0 || size == 0)
        return 0;
    if (mode == CHKT3_MODE_CLEAR) {
        shadow_clear(vm, (void *)ptr, size);
        return 0;
    }
    // Only a live heap block is tracked; a freed one is the pointer check's.
    if ((const char *)ptr >= vm->heap_seg &&
        (const char *)ptr < vm->heap_seg + vm->heap_committed) {
        HeapBlockInfo info;
        if (!heap_alloc_find(vm->heap_alloc, (void *)ptr, &info) || info.freed)
            return 0;
    }
    if (kind == TY_VOID || kind == TY_PTR)
        return 0;
    if (kind == TY_CHAR) {
        // Any object may be read as chars; a char store erases the stamp.
        if (mode == CHKT3_MODE_STAMP)
            shadow_clear(vm, (void *)ptr, size);
        return 0;
    }
    unsigned char *s = shadow_at(vm, (void *)ptr, size,
                                 mode == CHKT3_MODE_STAMP);
    if (!s)
        return 0;
    if (mode == CHKT3_MODE_STAMP) {
        memset(s, kind, size);
        return 0;
    }
    unsigned char actual = s[0];
    if (actual == 0)
        return 0;
    for (size_t i = 1; i < size; i++)
        if (s[i] != actual)
            return 0;
    if (actual == (unsigned char)kind)
        return 0;
    printf("\n========== TYPE MISMATCH DETECTED ==========\n");
    printf("Pointer type mismatch on dereference\n");
    printf("Address:  0x%llx\n", ptr);
    printf("Expected: %s\n", type_name(kind));
    printf("Actual:   %s\n", type_name(actual));
    printf("PC:       0x%llx (offset: %lld)\n", (long long)vm->pc,
           (long long)vm->pc);
    printf("============================================\n");
    return -1;
}

int cc_safety_exec_heap(VirtualMachine *vm, int op) {
    if (op == CHKT3)
        return op_chkt3(vm);
    return -1;
}
