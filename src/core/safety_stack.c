// VM safety, stack side: frame epochs, canaries, STKTAG and liveness tracking.
// The dispatch loop reaches these through its one `op_safety` label
// (cc_safety_exec), so the -0 loop has no label of its own for them.

#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"
#include "safety.h"

// ---- frame epochs (--safety=dangling) ----
//
// Each frame that owns an escaping local pushes an epoch at FRMENT and retires
// it at FRMEXIT (or when longjmp or the debugger discards the frame). A block
// that declares an escaping local pushes one of its own at SCOPEIN, above its
// frame's, and retires it at SCOPEOUT or with the frame. live_epochs answers
// "is the scope that made this pointer still live?" in O(1); frame_epochs
// keeps the order for truncation.

static void frame_epoch_push(VirtualMachine *vm, long long *bp,
                             unsigned long long epoch, unsigned char depth) {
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
        unsigned char *ndp = realloc(fe->depths, (size_t)cap * sizeof *ndp);
        if (ndp)
            fe->depths = ndp;
        if (!nbps || !nep || !ndp)
            return; // untracked scope: its pointers fall back to the range check
        fe->capacity = cap;
    }
    fe->bps[fe->count]    = bp;
    fe->epochs[fe->count] = epoch;
    fe->depths[fe->count] = depth;
    fe->count++;
    hashmap_put_int(&vm->live_epochs, (long long)epoch, (void *)1);
}

static inline void frame_epoch_pop(VirtualMachine *vm) {
    FrameEpochs *fe = &vm->frame_epochs;
    fe->count--;
    hashmap_delete_int(&vm->live_epochs, (long long)fe->epochs[fe->count]);
}

// Retire the running frame's epoch and its blocks'.
static inline void frame_epoch_pop_if_owner(VirtualMachine *vm) {
    FrameEpochs *fe = &vm->frame_epochs;
    while (fe->count > 0 && fe->bps[fe->count - 1] == vm->bp)
        frame_epoch_pop(vm);
}

// Retire the running frame's blocks at `depth` or deeper.
static void block_epochs_retire(VirtualMachine *vm, int depth) {
    FrameEpochs *fe = &vm->frame_epochs;
    while (fe->count > 0 && fe->bps[fe->count - 1] == vm->bp &&
           fe->depths[fe->count - 1] >= depth)
        frame_epoch_pop(vm);
}

// The running frame's epoch for scope `depth` (0 = the frame itself); false
// when that scope is not open, as after a jump into a block.
static bool scope_epoch(VirtualMachine *vm, int depth,
                        unsigned long long *out) {
    FrameEpochs *fe = &vm->frame_epochs;
    for (int i = fe->count - 1; i >= 0 && fe->bps[i] == vm->bp; i--) {
        if (fe->depths[i] == depth) {
            *out = fe->epochs[i];
            return true;
        }
    }
    return false;
}

// The running frame's epoch, 0 when it has none.
unsigned long long cc_safety_frame_epoch(VirtualMachine *vm) {
    unsigned long long epoch;
    return scope_epoch(vm, 0, &epoch) ? epoch : 0;
}

// Whether `epoch`, recorded for the stack address `ptr`, is that of a frame
// still on this thread's stack. Threads number their epochs separately.
bool cc_safety_epoch_live(VirtualMachine *vm, long long ptr,
                          unsigned long long epoch) {
    return epoch && ptr >= (long long)vm->stack_seg &&
           ptr < (long long)vm->initial_sp &&
           hashmap_get_int(&vm->live_epochs, (long long)epoch) != NULL;
}

// Retire every frame below `new_bp` (longjmp can discard several at once).
static void frame_epoch_truncate_to(VirtualMachine *vm, long long *new_bp) {
    FrameEpochs *fe = &vm->frame_epochs;
    while (fe->count > 0 && fe->bps[fe->count - 1] < new_bp)
        frame_epoch_pop(vm);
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

// The epoch of a range a live frame uses but does not track.
#define EPOCH_IN_USE 0ULL

// Retained stack address ranges. Stack addresses are reused across frames, so
// a range is kept after its frame dies. The newest range wins where two overlap,
// because a live frame's locals never overlap a deeper, newer frame's.
static void stack_interval_insert(VirtualMachine *vm, long long lo,
                                  long long hi, unsigned long long epoch) {
    if (hi <= lo)
        return;
    long long neg = -lo; // see StackIntervals
    lo            = -hi;
    hi            = neg;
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

// FRMENT [flags|spill_count<<8] [ranges]: runs right after ENT3 in a function
// with frame checks. Spilled parameters move down one slot to make room for the
// canary at bp[-1]; the epoch flag and the ranges are patched in once the body
// is generated.
static int cc_op_FRMENT(VirtualMachine *vm) {
    InstrWord word   = cc_read_word(vm);
    int       spill  = (int)(word >> FRMENT_SPILL_SHIFT);
    InstrWord ranges = cc_read_word(vm);
    if (word & FRMENT_CANARY) {
        for (int i = spill - 1; i >= 0; i--)
            vm->bp[-2 - i] = vm->bp[-1 - i];
        vm->bp[-1] = vm->stack_canary;
    }
    // Only a frame with a tagged or recorded local needs an epoch. Every frame
    // exit pops by bp, so frames that skip the push stay in step.
    if (word & FRMENT_CFI)
        cfi_shadow_push(vm);
    if ((vm->flags & CCCC_UNINIT_DETECTION) && vm->init_state.used > 0)
        for (long long *a = vm->sp; a < vm->bp; a++) // the new frame's slots
            hashmap_delete_int(&vm->init_state, (long long)a);
    if (word & FRMENT_EPOCH)
        frame_epoch_push(vm, vm->bp, ++vm->frame_epoch_counter, 0);
    if (ranges && (vm->flags & CCCC_DANGLING_DETECT)) {
        const FrameRange *r = &vm->frame_ranges.at[ranges];
        for (int n = r->size; n > 0; n--) {
            r++;
            long long lo = (long long)(vm->bp + r->offset);
            stack_interval_insert(vm, lo, lo + r->size, EPOCH_IN_USE);
        }
    }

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

// The epoch of the range holding `ptr`.
static bool stack_interval_stab(VirtualMachine *vm, long long ptr,
                                unsigned long long *out_epoch) {
    ptr = -ptr - 1; // see StackIntervals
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

// STKTAG: tag an escaping local's extent with its scope's epoch, so a pointer
// into it is recognised as dangling after its frame or block has gone, even once
// a deeper call's frame has re-covered the address.
// Format: [STKTAG] [align:..|scope:..] [offset:i64] [size:i64]
static int cc_op_STKTAG(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int align_log = (int)((operands >> LEA3_ALIGN_SHIFT) & LEA3_ALIGN_MASK);
    int scope     = (int)(operands >> LEA3_SCOPE_SHIFT);
    long long offset = cc_read_i64(vm);
    long long size   = cc_read_i64(vm);
    if (!(vm->flags & CCCC_DANGLING_DETECT))
        return 0;
    if (operands & STKTAG_AT_SP) {
        long long sp = (long long)vm->sp;
        stack_interval_insert(vm, sp, sp + size, EPOCH_IN_USE);
        return 0;
    }

    unsigned long long epoch;
    if (!scope_epoch(vm, scope, &epoch))
        epoch = EPOCH_IN_USE; // a jump into the block skipped its SCOPEIN
    long long lo = (long long)(vm->bp + offset);
    if (align_log)
        lo = cc_align_up_ll(lo, 8LL << align_log);
    stack_interval_insert(vm, lo, lo + size, epoch);
    return 0;
}

int cc_safety_chkp3_dangling(VirtualMachine *vm, long long ptr) {
    // Two layers. A stack address below sp belongs to a frame that has
    // returned. One at or above sp may belong to a returned frame whose
    // address a deeper call has re-covered; that is found through the epoch
    // of the range holding it.
    uintptr_t          p              = (uintptr_t)ptr;
    bool               range_dangling = p >= (uintptr_t)vm->stack_seg &&
                               p < (uintptr_t)vm->sp;
    unsigned long long epoch;
    if (range_dangling || (stack_interval_stab(vm, ptr, &epoch) &&
                           epoch != EPOCH_IN_USE &&
                           !hashmap_get_int(&vm->live_epochs,
                                            (long long)epoch))) {
        printf("\n========== DANGLING STACK POINTER ==========\n");
        printf("Dereferenced a pointer to a local whose frame has returned "
               "or whose block has ended\n");
        printf("Address:    0x%llx\n", (unsigned long long)p);
        if (range_dangling)
            printf("Current SP: 0x%llx (address is below live stack -> "
                   "frame is dead)\n",
                   (unsigned long long)(uintptr_t)vm->sp);
        else
            printf("The scope that owns it is no longer live\n");
        printf("Current PC: 0x%llx (offset: %lld)\n", (long long)vm->pc,
               (long long)vm->pc);
        printf("============================================\n");
        return -1;
    }
    return 0;
}

// ---- block epochs (--safety=dangling) ----

// SCOPEIN [depth]: enter a block that owns an escaping local. A jump out of an
// earlier visit (break, continue, goto) skipped its SCOPEOUT, so any epoch at
// this depth or deeper is stale and goes first.
static int cc_op_SCOPEIN(VirtualMachine *vm) {
    int depth = (int)cc_read_word(vm);
    if (!(vm->flags & CCCC_DANGLING_DETECT))
        return 0;
    block_epochs_retire(vm, depth);
    frame_epoch_push(vm, vm->bp, ++vm->frame_epoch_counter,
                     (unsigned char)depth);
    return 0;
}

// SCOPEOUT [depth]: leave the block at `depth`; its locals are dead.
static int cc_op_SCOPEOUT(VirtualMachine *vm) {
    int depth = (int)cc_read_word(vm);
    if (vm->flags & CCCC_DANGLING_DETECT)
        block_epochs_retire(vm, depth);
    return 0;
}

// ---- --safety=uninit ----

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
        case STKTAG:   return cc_op_STKTAG(vm);
        case SCOPEIN:  return cc_op_SCOPEIN(vm);
        case SCOPEOUT: return cc_op_SCOPEOUT(vm);
        case CHKI:     return cc_op_CHKI(vm);
        case MARKI:    return cc_op_MARKI(vm);
        case CHKT3:    return cc_safety_exec_heap(vm, op);
    }
    return -1;
}
