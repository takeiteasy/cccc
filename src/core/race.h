#ifndef CCCC_RACE_H
#define CCCC_RACE_H

#include "vm.h"

// -fthread-safety's race checker: a vector clock per guest thread, and the
// last few accesses to each 8 bytes of memory. Two accesses race when nothing
// orders them. vm->race_on is set once the program has a second thread; every
// call below is a no-op before that, and needs the GIL unless noted.

enum { RACE_READ = 0, RACE_WRITE = 1, RACE_ATOMIC = 2 };

typedef enum { RACE_LOAD, RACE_STORE, RACE_RMW } RaceAtomicOp;

// Order bits of an atomic opcode's operand: Node.atomic_mo (order + 1, 0 for
// seq_cst), then a CAS's failure order. Bits 0-4 are the width.
#define RACE_ORDER_SHIFT      8
#define RACE_FAIL_ORDER_SHIFT 12

// Set when the value is the first 8 bytes of each 16: the VM keeps a long
// double as a double.
#define ATOMIC_HALF_VALUE (1LL << 16)

// RACECHK's operand: the bytes to check, [signed offset:16][length:32], and how
// many of the following accesses at the register's address it stands for.
#define RACECHK_IMM(offset, len, covers)                                       \
    ((long long)((offset) & 0xffff) | (long long)(len) << 16 |                 \
     (long long)(covers) << 48)

// RACEATOM's operand: [size:32][order bits:8], and how many of the following
// accesses to the object it stands for.
#define RACEATOM_IMM(size, order, covers)                                      \
    ((long long)(size) | (long long)(order) << 32 | (long long)(covers) << 48)

void cc_race_access(VirtualMachine *vm, const void *addr, size_t size,
                    int kind);
void cc_race_check_as(VirtualMachine *vm, const void *addr, long long imm,
                      int kind);
void cc_race_atomic(VirtualMachine *vm, const void *addr, size_t size,
                    RaceAtomicOp op, int order_bits);
void cc_race_atomic_as(VirtualMachine *vm, const void *addr, long long imm,
                       RaceAtomicOp op);
void cc_race_fence(VirtualMachine *vm, int order_bits);

// Reports what a memory or string function is about to access, to the
// watchpoints too; other names do nothing.
void cc_trace_library_call(VirtualMachine *vm, const char *name,
                           const long long *args, int nargs);

// Threads. A slot numbers a running thread; 0 is main.
// Created by the running thread, or by a library.
int  cc_race_thread_new(VirtualMachine *vm, bool from_host);
void cc_race_thread_join(VirtualMachine *vm, int slot);
// May be called without the GIL.
void cc_race_thread_end(VirtualMachine *vm, int slot);
// The running thread's slot (threads.c).
int cccc_thrd_race_slot(VirtualMachine *vm);

// A lock, once flag or other object passes the releaser's clock to whoever
// acquires it next. NULL stands for all host code.
void cc_race_release(VirtualMachine *vm, const void *object);
void cc_race_acquire(VirtualMachine *vm, const void *object);

// The memory has a new owner or none. May be called without the GIL.
void cc_race_forget(VirtualMachine *vm, const void *addr, size_t size);
// A block of the host allocator is about to be freed.
void cc_race_forget_host_block(VirtualMachine *vm, void *ptr);

// A test is over: main continues after everything done so far.
void cc_race_settle(VirtualMachine *vm);
// The program was compiled again, perhaps without the flag.
void cc_race_recompiled(VirtualMachine *vm);
void cc_race_free(VirtualMachine *vm);

#endif
