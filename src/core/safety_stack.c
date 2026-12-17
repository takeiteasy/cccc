// VM safety, stack side: frame epochs, canaries, STKTAG and liveness tracking.
// The dispatch loop reaches these through its one `op_safety` label
// (cc_safety_exec), so the -0 loop has no label of its own for them.

#include "internal.h"

// ---- frame epochs (--safety=dangling) ----
//
// Each frame that owns an escaping local pushes an epoch at FRMENT and retires
// it at FRMEXIT (or when longjmp or the debugger discards the frame).
// live_epochs answers "is the frame that made this pointer still on the
// stack?" in O(1); frame_epochs keeps the order for truncation.

static void frame_epoch_push(VirtualMachine *vm, long long *bp,
                             unsigned long long epoch) {
    FrameEpochs *fe = &vm->frame_epochs;
    if (fe->count == fe->capacity) {
        int                 cap  = fe->capacity ? fe->capacity * 2 : 64;
        long long         **nbps = realloc(fe->bps, (size_t)cap * sizeof *nbps);
        if (nbps)
            fe->bps = nbps;
        unsigned long long *nep =
            realloc(fe->epochs, (size_t)cap * sizeof *nep);
        if (nep)
            fe->epochs = nep;
        if (!nbps || !nep)
            return; // untracked frame: its pointers fall back to the range check
        fe->capacity = cap;
    }
    fe->bps[fe->count]    = bp;
    fe->epochs[fe->count] = epoch;
    fe->count++;
    hashmap_put_int(&vm->live_epochs, (long long)epoch, (void *)1);
}

static inline void frame_epoch_pop_if_owner(VirtualMachine *vm) {
    FrameEpochs *fe = &vm->frame_epochs;
    if (fe->count > 0 && fe->bps[fe->count - 1] == vm->bp) {
        fe->count--;
        hashmap_delete_int(&vm->live_epochs, (long long)fe->epochs[fe->count]);
    }
}

// Retire every frame below `new_bp` (longjmp can discard several at once).
static void frame_epoch_truncate_to(VirtualMachine *vm, long long *new_bp) {
    FrameEpochs *fe = &vm->frame_epochs;
    while (fe->count > 0 && fe->bps[fe->count - 1] < new_bp) {
        fe->count--;
        hashmap_delete_int(&vm->live_epochs, (long long)fe->epochs[fe->count]);
    }
}

// ---- control-flow integrity (--safety=cfi) ----
//
// FRMENT records the return address a frame entered with and FRMEXIT compares
// it with the slot as the frame leaves, so an overwritten return address is
// caught before LEV3 jumps through it. Entries are keyed by bp: a tail call
// reuses the frame (its callee pushes a fresh entry at the same bp), and
// longjmp and the debugger drop the frames they discard.

static void cfi_shadow_push(VirtualMachine *vm) {
    ShadowStack *sh = &vm->cfi_shadow;
    while (sh->count > 0 && sh->bps[sh->count - 1] <= vm->bp)
        sh->count--; // a dead frame at or below this one
    if (vm->bp + 1 >= vm->initial_sp)
        return; // entered from the host: no return slot
    if (sh->count == sh->capacity) {
        int         cap   = sh->capacity ? sh->capacity * 2 : 64;
        long long **nbps  = realloc(sh->bps, (size_t)cap * sizeof *nbps);
        if (nbps)
            sh->bps = nbps;
        long long *nrets = realloc(sh->rets, (size_t)cap * sizeof *nrets);
        if (nrets)
            sh->rets = nrets;
        if (!nbps || !nrets)
            return; // unchecked frame
        sh->capacity = cap;
    }
    sh->bps[sh->count]  = vm->bp;
    sh->rets[sh->count] = vm->bp[1];
    sh->count++;
}

static int cfi_shadow_check(VirtualMachine *vm) {
    ShadowStack *sh = &vm->cfi_shadow;
    if (sh->count == 0 || sh->bps[sh->count - 1] != vm->bp)
        return 0;
    sh->count--;
    long long expected = sh->rets[sh->count];
    long long actual   = vm->bp[1];
    if (expected == actual)
        return 0;
    printf("\n========== CFI VIOLATION ==========\n");
    printf("Control flow integrity violation detected!\n");
    printf("Expected return address: 0x%llx\n", expected);
    printf("Actual return address:   0x%llx\n", actual);
    printf("Current PC offset:       %lld\n", (long long)vm->pc);
    printf("This indicates a ROP attack or stack corruption.\n");
    printf("====================================\n");
    return -1;
}

// Retire every frame below `new_bp` (longjmp, or the debugger's return).
void cc_safety_frames_unwind(VirtualMachine *vm, long long *new_bp) {
    if (vm->frame_epochs.count)
        frame_epoch_truncate_to(vm, new_bp);
    ShadowStack *sh = &vm->cfi_shadow;
    while (sh->count > 0 && sh->bps[sh->count - 1] < new_bp)
        sh->count--;
}

// FRMENT [flags|spill_count<<8]: runs right after ENT3 in a function with frame
// checks. Spilled parameters move down one slot to make room for the canary at
// bp[-1]; the epoch flags are patched in once the body is generated.
static int cc_op_FRMENT(VirtualMachine *vm) {
    InstrWord word  = cc_read_word(vm);
    int       spill = (int)(word >> FRMENT_SPILL_SHIFT);
    if (word & FRMENT_CANARY) {
        for (int i = spill - 1; i >= 0; i--)
            vm->bp[-2 - i] = vm->bp[-1 - i];
        vm->bp[-1] = vm->stack_canary;
    }
    // Only a frame that owns an escaping local needs an epoch: STKTAG and a
    // recorded LEA3R are the sole readers of the current one, and every frame
    // exit pops by bp, so frames that skip the push stay in step.
    if (word & FRMENT_CFI)
        cfi_shadow_push(vm);
    if ((vm->flags & CCCC_UNINIT_DETECTION) && vm->init_state.used > 0)
        for (long long *a = vm->sp; a < vm->bp; a++) // the new frame's slots
            hashmap_delete_int(&vm->init_state, (long long)a);
    if ((word & FRMENT_EPOCH_AGG) ||
        ((word & FRMENT_EPOCH_SCALAR) && (vm->flags & CCCC_DANGLING_DETECT)))
        frame_epoch_push(vm, vm->bp, ++vm->frame_epoch_counter);

    if (vm->flags & CCCC_STACK_INSTR) {
        // Past 75% of the initial stack is a warning, or an error under
        // stack-errors.
        long long used = (char *)vm->initial_sp - (char *)vm->sp;
        if (used > (long long)(vm->poolsize * sizeof(long long) * 3 / 4)) {
            if (vm->flags & CCCC_STACK_INSTR_ERRORS) {
                printf("\n===========================================\n");
                printf("STACK OVERFLOW: Stack usage exceeded 75%% threshold\n");
                printf("  Stack used: %lld bytes\n", used);
                printf("  Stack size: %lld bytes\n",
                       (long long)(vm->poolsize * sizeof(long long)));
                printf("===========================================\n");
                return -1;
            } else if (vm->debug_vm) {
                printf("WARNING: Stack usage %lld bytes exceeds threshold\n",
                       used);
            }
        }
    }
    return 0;
}

// FRMEXIT [flags]: runs before the frame is torn down by LEV3 or CALLT.
static int cc_op_FRMEXIT(VirtualMachine *vm) {
    long long flags = cc_read_word(vm);
    if ((flags & FRMEXIT_CANARY) && (vm->flags & CCCC_STACK_CANARIES) &&
        vm->bp[-1] != vm->stack_canary) {
        printf("\n========== STACK OVERFLOW DETECTED ==========\n");
        printf("Stack canary corrupted!\n");
        printf("Expected: 0x%llx\n", vm->stack_canary);
        printf("Found:    0x%llx\n", vm->bp[-1]);
        printf("PC:       0x%llx (offset: %lld)\n", (long long)vm->pc,
               (long long)vm->pc);
        printf("This indicates a stack buffer overflow.\n");
        printf("=============================================\n");
        return -1;
    }
    if (flags & FRMEXIT_EPOCH)
        frame_epoch_pop_if_owner(vm);
    if (flags & FRMEXIT_CFI)
        return cfi_shadow_check(vm);
    return 0;
}

// LEA3R: LEA3 that also tags the address with the current frame's epoch, so a
// pointer to a local can be recognised as dangling after its frame has gone,
// even once a deeper call's frame has re-covered the address.
static int cc_op_LEA3R(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd;
    DECODE_R(operands, rd);
    bool      no_record = (operands & LEA3_NO_RECORD) != 0;
    int align_log = (int)((operands >> LEA3_ALIGN_SHIFT) & LEA3_ALIGN_MASK);
    long long offset    = cc_read_i64(vm);

    if (rd == REG_ZERO)
        return 0;
    long long addr = (long long)(vm->bp + offset);
    if (align_log)
        addr = cc_align_up_ll(addr, 8LL << align_log);
    vm->regs[rd] = addr;

    if (!(vm->flags & CCCC_DANGLING_DETECT))
        return 0;
    if (!no_record) {
        if (vm->frame_epochs.count > 0)
            hashmap_put_int(&vm->stack_ptr_epochs, addr,
                            (void *)(intptr_t)vm->frame_epochs
                                .epochs[vm->frame_epochs.count - 1]);
    } else if (vm->stack_ptr_epochs.used > 0) {
        // A live frame owns addr now, so a tag a dead frame left is stale.
        hashmap_delete_int(&vm->stack_ptr_epochs, addr);
    }
    return 0;
}

// Retained stack address ranges. Stack addresses are reused across frames, so
// a range is kept after its frame dies. Ranges are disjoint and sorted: the
// newest range wins where two overlap, because a live frame's locals never
// overlap a deeper, newer frame's.
static void stack_interval_insert(VirtualMachine *vm, long long lo,
                                  long long hi, unsigned long long epoch) {
    if (hi <= lo)
        return;
    StackIntervals *si = &vm->stack_intervals;
    typedef typeof(*si->iv) Iv;

    // [first, last) overlaps [lo, hi): first is the first range ending past lo,
    // last the first starting at or after hi.
    int first = 0;
    for (int b = si->count; first < b;) {
        int m = first + (b - first) / 2;
        if (si->iv[m].hi > lo)
            b = m;
        else
            first = m + 1;
    }
    int last = first;
    for (int b = si->count; last < b;) {
        int m = last + (b - last) / 2;
        if (si->iv[m].lo >= hi)
            b = m;
        else
            last = m + 1;
    }

    if (last == first + 1 && si->iv[first].lo == lo && si->iv[first].hi == hi) {
        si->iv[first].epoch = epoch; // an exact repeat, the hot-loop case
        return;
    }

    Iv left = {0}, right = {0};
    bool has_left  = first < last && si->iv[first].lo < lo;
    bool has_right = first < last && si->iv[last - 1].hi > hi;
    if (has_left)
        left = (Iv){si->iv[first].lo, lo, si->iv[first].epoch};
    if (has_right)
        right = (Iv){hi, si->iv[last - 1].hi, si->iv[last - 1].epoch};

    int removed = last - first;
    int added   = 1 + has_left + has_right;
    int need    = si->count - removed + added;
    if (need > si->capacity) {
        int cap = si->capacity ? si->capacity : 64;
        while (cap < need)
            cap *= 2;
        void *niv = realloc(si->iv, (size_t)cap * sizeof *si->iv);
        if (!niv)
            return; // untracked range: falls back to the range check
        si->iv       = niv;
        si->capacity = cap;
    }
    memmove(si->iv + first + added, si->iv + last,
            (size_t)(si->count - last) * sizeof *si->iv);
    int at = first;
    if (has_left)
        si->iv[at++] = left;
    si->iv[at++] = (Iv){lo, hi, epoch};
    if (has_right)
        si->iv[at++] = right;
    si->count = need;
}

// The epoch of the range holding `ptr`.
static bool stack_interval_stab(VirtualMachine *vm, long long ptr,
                                unsigned long long *out_epoch) {
    const StackIntervals *si = &vm->stack_intervals;
    int                   a = 0, b = si->count;
    while (a < b) { // first range ending past ptr
        int m = a + (b - a) / 2;
        if (si->iv[m].hi > ptr)
            b = m;
        else
            a = m + 1;
    }
    if (a == si->count || si->iv[a].lo > ptr)
        return false;
    *out_epoch = si->iv[a].epoch;
    return true;
}

// STKTAG: tag an escaping aggregate's extent with the frame's epoch so an
// interior pointer (`&arr[i]`, never recorded by LEA3R) resolves to it.
// Format: [STKTAG] [align:..] [offset:i64] [size:i64]
static int cc_op_STKTAG(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int align_log = (int)((operands >> LEA3_ALIGN_SHIFT) & LEA3_ALIGN_MASK);
    long long offset = cc_read_i64(vm);
    long long size   = cc_read_i64(vm);

    if ((vm->flags & CCCC_DANGLING_DETECT) && vm->frame_epochs.count > 0) {
        long long lo = (long long)(vm->bp + offset);
        if (align_log)
            lo = cc_align_up_ll(lo, 8LL << align_log);
        stack_interval_insert(
            vm, lo, lo + size,
            vm->frame_epochs.epochs[vm->frame_epochs.count - 1]);
    }
    return 0;
}

int cc_safety_chkp3_dangling(VirtualMachine *vm, long long ptr) {
    // Two layers. A stack address below sp belongs to a frame that has
    // returned. One at or above sp may belong to a returned frame whose
    // address a deeper call has re-covered; that is found through the
    // epoch tagged on the exact address (LEA3R), or on the range holding
    // it (STKTAG, for `&arr[i]`).
    uintptr_t p              = (uintptr_t)ptr;
    bool      range_dangling = p >= (uintptr_t)vm->stack_seg &&
                               p < (uintptr_t)vm->sp;
    bool      epoch_dangling = false;
    bool      interior       = false;
    if (!range_dangling) {
        void              *tagged = hashmap_get_int(&vm->stack_ptr_epochs,
                                                    ptr);
        unsigned long long iv_epoch;
        if (tagged) {
            // A dead frame's exact tag can sit where a live frame's
            // object now is: prefer a live range holding the address.
            epoch_dangling =
                !hashmap_get_int(&vm->live_epochs,
                                 (long long)(intptr_t)tagged) &&
                !(stack_interval_stab(vm, ptr, &iv_epoch) &&
                  hashmap_get_int(&vm->live_epochs, (long long)iv_epoch));
        } else if (stack_interval_stab(vm, ptr, &iv_epoch) &&
                   !hashmap_get_int(&vm->live_epochs,
                                    (long long)iv_epoch)) {
            epoch_dangling = interior = true;
        }
    }
    if (range_dangling || epoch_dangling) {
        printf("\n========== DANGLING STACK POINTER ==========\n");
        printf("Dereferenced a pointer into a stack frame that has "
               "already returned\n");
        printf("Address:    0x%llx\n", (unsigned long long)p);
        if (range_dangling)
            printf("Current SP: 0x%llx (address is below live stack -> "
                   "frame is dead)\n",
                   (unsigned long long)(uintptr_t)vm->sp);
        else
            printf("Creating frame's epoch is no longer live "
                   "(dereferenced through %s)\n",
                   interior ? "an interior pointer into a deeper call"
                            : "a deeper call");
        printf("Current PC: 0x%llx (offset: %lld)\n", (long long)vm->pc,
               (long long)vm->pc);
        printf("============================================\n");
        return -1;
    }
    return 0;
}

// ---- --safety=stack: liveness of declared variables ----

static int cc_op_SCOPEIN(VirtualMachine *vm) {
    int scope_id = (int)cc_read_word(vm);
    if (!(vm->flags & CCCC_STACK_INSTR) || scope_id >= vm->scope_vars_capacity)
        return 0;
    ScopeVars *sv = &vm->scope_vars[scope_id];
    for (int i = 0; i < sv->count; i++) {
        StackVarMeta *meta = sv->v[i];
        meta->is_alive     = 1;
        meta->bp           = (long long)vm->bp;
        // One entry per activation, keyed by address: recursion enters the
        // same scope with different bps.
        hashmap_put_int(&vm->stack_var_active,
                        (long long)vm->bp + meta->offset, meta);
    }
    return 0;
}

static int cc_op_SCOPEOUT(VirtualMachine *vm) {
    int scope_id = (int)cc_read_word(vm);
    if (!(vm->flags & CCCC_STACK_INSTR) || scope_id >= vm->scope_vars_capacity)
        return 0;
    ScopeVars *sv = &vm->scope_vars[scope_id];
    for (int i = 0; i < sv->count; i++) {
        StackVarMeta *meta = sv->v[i];
        hashmap_delete_int(&vm->stack_var_active,
                           (long long)vm->bp + meta->offset);
        if (meta->bp == (long long)vm->bp)
            meta->is_alive = 0;
    }
    return 0;
}

// CHKL [offset:i64] [scope_id]: the variable must be live in this activation.
static int cc_op_CHKL(VirtualMachine *vm) {
    long long offset   = cc_read_i64(vm);
    int       scope_id = (int)cc_read_word(vm);
    if (!(vm->flags & CCCC_STACK_INSTR))
        return 0;
    if (hashmap_get_int(&vm->stack_var_active, (long long)vm->bp + offset))
        return 0;
    StackVarMeta *meta = (StackVarMeta *)hashmap_get_int(
        &vm->stack_var_meta, stack_var_meta_key(scope_id, offset));
    if (!meta)
        return 0;
    if (vm->flags & CCCC_STACK_INSTR_ERRORS) {
        printf("\n========== USE AFTER SCOPE/RETURN DETECTED ==========\n");
        printf("Variable '%s' at bp%+lld accessed while not live (its scope "
               "has exited or its function has returned)\n",
               meta->name, meta->offset);
        printf("PC: 0x%llx (offset: %lld)\n", (long long)vm->pc,
               (long long)vm->pc);
        printf("=======================================================\n");
        return -1;
    }
    if (vm->debug_vm)
        printf("WARNING: Variable '%s' accessed while not live\n", meta->name);
    return 0;
}

static int cc_op_MARKR(VirtualMachine *vm) {
    long long offset = cc_read_i64(vm);
    if (!(vm->flags & CCCC_STACK_INSTR))
        return 0;
    StackVarMeta *meta = (StackVarMeta *)hashmap_get_int(
        &vm->stack_var_active, (long long)vm->bp + offset);
    if (meta)
        meta->read_count++;
    return 0;
}

static int cc_op_MARKW(VirtualMachine *vm) {
    long long offset = cc_read_i64(vm);
    if (!(vm->flags & CCCC_STACK_INSTR))
        return 0;
    StackVarMeta *meta = (StackVarMeta *)hashmap_get_int(
        &vm->stack_var_active, (long long)vm->bp + offset);
    if (meta) {
        meta->write_count++;
        meta->initialized = 1;
    }
    return 0;
}

static int cc_op_CHKI(VirtualMachine *vm) {
    long long offset = cc_read_i64(vm);
    if (!(vm->flags & CCCC_UNINIT_DETECTION))
        return 0;
    long long addr = (long long)(vm->bp + offset);
    if (hashmap_get_int(&vm->init_state, addr))
        return 0;
    printf("\n========== UNINITIALIZED VARIABLE READ ==========\n");
    printf("Attempted to read uninitialized variable\n");
    printf("Stack offset: %lld\n", offset);
    printf("Address:      0x%llx\n", addr);
    printf("BP:           0x%llx\n", (long long)vm->bp);
    printf("PC:           0x%llx (offset: %lld)\n", (long long)vm->pc,
           (long long)vm->pc);
    printf("================================================\n");
    return -1;
}

static int cc_op_MARKI(VirtualMachine *vm) {
    long long offset = cc_read_i64(vm);
    if (vm->flags & CCCC_UNINIT_DETECTION)
        hashmap_put_int(&vm->init_state, (long long)(vm->bp + offset),
                        (void *)1);
    return 0;
}

// One entry for every stack-safety opcode; the dispatch loop's `op_safety`
// label calls it. Nonzero is a violation, as for any handler.
int cc_safety_exec(VirtualMachine *vm, int op) {
    switch (op) {
        case FRMENT:   return cc_op_FRMENT(vm);
        case FRMEXIT:  return cc_op_FRMEXIT(vm);
        case LEA3R:    return cc_op_LEA3R(vm);
        case STKTAG:   return cc_op_STKTAG(vm);
        case SCOPEIN:  return cc_op_SCOPEIN(vm);
        case SCOPEOUT: return cc_op_SCOPEOUT(vm);
        case CHKL:     return cc_op_CHKL(vm);
        case MARKR:    return cc_op_MARKR(vm);
        case MARKW:    return cc_op_MARKW(vm);
        case CHKI:     return cc_op_CHKI(vm);
        case MARKI:    return cc_op_MARKI(vm);
        case CHKT3:    return cc_safety_exec_heap(vm, op);
    }
    return -1;
}
