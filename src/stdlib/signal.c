// signal.h stdlib: VM-managed signal handling for signal() and raise()
#include "../cccc.h"
#include "bytecode.h"
#include "vm_runtime.h"
#include <signal.h>

/* Set from signal context by _cccc_sig_shim, read by the dispatch loop. */
volatile sig_atomic_t _cccc_pending[CCCC_NSIG];
volatile sig_atomic_t _cccc_any_pending;

/* The host-level handler for a guest handler: records the signal and leaves
   the delivery to the dispatch loop. */
void _cccc_sig_shim(int sig) {
    if (sig > 0 && sig < CCCC_NSIG) {
        _cccc_pending[sig] = 1;
        __atomic_store_n(&_cccc_any_pending, 1, __ATOMIC_RELAXED);
    }
}

// The running thread's frames. Created when the thread first takes a handler
// and linked on vm->sig_blocks; the thread's ExecState carries the pointer
// between GIL hand-offs.
bool cccc_signal_can_nest(VirtualMachine *vm) {
    if (vm->sig_depth >= CCCC_SIG_FRAME_MAX)
        return false;
    if (vm->sig_frames)
        return true;
    SigFrames *frames = calloc(1, sizeof(*frames));
    if (!frames)
        return false;
    frames->next = vm->sig_blocks;
    if (frames->next)
        frames->next->prev = frames;
    vm->sig_blocks = frames;
    vm->sig_frames = frames;
    return true;
}

// Frees the frames of a thread that has ended, or all of them at teardown.
void cccc_signal_frames_free(VirtualMachine *vm, SigFrames *frames) {
    if (!frames)
        return;
    if (frames->prev)
        frames->prev->next = frames->next;
    else
        vm->sig_blocks = frames->next;
    if (frames->next)
        frames->next->prev = frames->prev;
    free(frames);
}

void cccc_signal_frames_free_all(VirtualMachine *vm) {
    while (vm->sig_blocks)
        cccc_signal_frames_free(vm, vm->sig_blocks);
    vm->sig_frames = NULL;
}

// A handler runs with its own signal blocked until it returns. Async delivery
// can land between any two instructions, so it also snapshots the registers;
// raise() runs at a call boundary, where the calling convention already
// protects the caller. With no room for a frame (nesting too deep, or out of
// memory) a raise() delivers without blocking.
void cccc_signal_enter_handler(VirtualMachine *vm, int sig, bool async) {
    if (!vm->sig_frames || vm->sig_depth >= CCCC_SIG_FRAME_MAX)
        return;
    SigFrames *frames = vm->sig_frames;
    int        depth  = vm->sig_depth++;
    frames->frame[depth] = (SigFrame){.sig           = sig,
                                      .saved_blocked = vm->sig_blocked,
                                      .sp_at_entry   = vm->sp,
                                      .saved_pc      = vm->pc,
                                      .async         = async};
    if (async) {
        memcpy(frames->saved[depth].regs, vm->regs, sizeof(vm->regs));
        memcpy(frames->saved[depth].fregs, vm->fregs, sizeof(vm->fregs));
    }
    vm->sig_blocked |= 1u << (unsigned)(sig - 1);
}

// A handler has returned once sp is back above where it was entered; there is
// no opcode for the return, and this holds for a longjmp out of the handler.
void cccc_signal_poll_handler_returns(VirtualMachine *vm) {
    while (vm->sig_depth > 0) {
        SigFrame *f = &vm->sig_frames->frame[vm->sig_depth - 1];
        if (vm->sp <= f->sp_at_entry)
            break;
        vm->sig_depth--;
        vm->sig_blocked = f->saved_blocked;
        // The registers come back only on a real return: sp one past the entry
        // and pc on the interruption point. After a longjmp out, REG_A0 holds
        // the setjmp result and must stay.
        if (f->async && vm->sp == f->sp_at_entry + 1 && vm->pc == f->saved_pc) {
            const AsyncRegSave *save = &vm->sig_frames->saved[vm->sig_depth];
            memcpy(vm->regs, save->regs, sizeof(vm->regs));
            memcpy(vm->fregs, save->fregs, sizeof(vm->fregs));
        }
        // A signal deferred while blocked may be deliverable now.
        __atomic_store_n(&_cccc_any_pending, 1, __ATOMIC_RELAXED);
    }
}

void register_signal_functions(VirtualMachine *vm) {
    (void)vm; // signal() and raise() are the VSIGNAL and VRAISE opcodes
}
