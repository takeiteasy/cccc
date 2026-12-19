/*
 CCCC: Comprehensiev C Compensation Compiler

 Copyright (C) 2025 George Watson

 This program is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"
#include "host.h"
#include <pthread.h>

// The preprocessor, parser, linker, macro expansion, codegen and serializer
// recurse once per nesting level, and a sanitizer build's frames are tens of
// KB, so deep input overflows the 8 MB main stack. Run them on a thread with
// a large lazily committed stack. An error longjmps to a landing pad on that
// thread and is re-raised after the join.
//
// Under AddressSanitizer or UndefinedBehaviorSanitizer a codegen frame is
// several times larger than the parser's, so input the parser accepts can
// still overflow the stack there; the stack is four times as large.
#if defined(__SANITIZE_ADDRESS__)
#define LARGE_STACK_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(undefined_behavior_sanitizer)
#define LARGE_STACK_ASAN 1
#endif
#endif

#ifdef LARGE_STACK_ASAN
#define LARGE_STACK_BYTES ((size_t)1 << 30)
#else
#define LARGE_STACK_BYTES ((size_t)256 << 20)
#endif

// Room kept free below the guard for the diagnostic and the unwind.
#define STACK_GUARD_MARGIN ((size_t)1 << 20)

typedef struct {
    VirtualMachine *vm;
    VirtualMachine *embed_vm;
    void          (*fn)(void *);
    void           *arg;
    volatile bool   failed;
} LargeStackJob;

static _Thread_local bool      t_on_large_stack;
static _Thread_local uintptr_t t_stack_floor;
static _Thread_local bool      t_stack_floor_known;

static void *large_stack_thread(void *p) {
    LargeStackJob *job = p;
    jmp_buf        jb;
    t_on_large_stack = true;
    cc_embed_vm      = job->embed_vm;
    if (job->vm->error_jmp_buf)
        job->vm->error_jmp_buf = &jb;
    if (setjmp(jb) == 0)
        job->fn(job->arg);
    else {
        job->failed = true;
        walk_memo_reset();
    }
    return NULL;
}

void cc_on_large_stack(VirtualMachine *vm, void (*fn)(void *), void *arg) {
    if (t_on_large_stack) {
        fn(arg);
        return;
    }
    LargeStackJob  job   = {.vm = vm, .embed_vm = cc_embed_vm, .fn = fn, .arg = arg};
    jmp_buf       *saved = vm->error_jmp_buf;
    // A failed job can leave these pointing at scopes on its freed stack.
    Scope *scope      = vm->compiler.scope;
    Scope *file_scope = vm->compiler.runtime_file_scope;
    Scope *macro_file = vm->compiler.comptime.macro_file_scope;
    pthread_attr_t attr;
    pthread_t      tid;
    bool           ran = false;
    if (pthread_attr_init(&attr) == 0) {
        ran = pthread_attr_setstacksize(&attr, LARGE_STACK_BYTES) == 0 &&
              pthread_create(&tid, &attr, large_stack_thread, &job) == 0;
        pthread_attr_destroy(&attr);
    }
    if (!ran) {
        fn(arg);
        return;
    }
    pthread_join(tid, NULL);
    vm->error_jmp_buf = saved;
    if (job.failed) {
        vm->compiler.scope              = scope;
        vm->compiler.runtime_file_scope = file_scope;
        vm->compiler.comptime.macro_file_scope   = macro_file;
        longjmp(*saved, 1);
    }
}

// Lowest address the calling thread may use before the guard fires, or 0 when
// the thread's stack bounds are unknown (no guard).
static uintptr_t stack_floor(void) {
    uintptr_t low  = 0;
    size_t    size = 0;
#if defined(__APPLE__)
    pthread_t self = pthread_self();
    size           = pthread_get_stacksize_np(self);
    low            = (uintptr_t)pthread_get_stackaddr_np(self) - size;
#elif defined(__linux__)
    pthread_attr_t attr;
    if (pthread_getattr_np(pthread_self(), &attr) == 0) {
        void *addr = NULL;
        if (pthread_attr_getstack(&attr, &addr, &size) == 0)
            low = (uintptr_t)addr;
        pthread_attr_destroy(&attr);
    }
#endif
    if (!low || !size)
        return 0;
    size_t margin = size / 4 < STACK_GUARD_MARGIN ? size / 4 : STACK_GUARD_MARGIN;
    return low + margin;
}

void cc_stack_check(VirtualMachine *vm, Token *tok) {
    if (!t_stack_floor_known) {
        t_stack_floor       = stack_floor();
        t_stack_floor_known = true;
    }
    if (t_stack_floor && (uintptr_t)__builtin_frame_address(0) < t_stack_floor)
        error_tok(vm, tok, "nesting too deep");
}
