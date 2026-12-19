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

 This file was original part of chibicc by Rui Ueyama (MIT)
 https://github.com/rui314/chibicc
*/

#pragma once

#include "cccc.h"
#include "vm.h"
#include "frontend.h"
#include "comptime_access.h"
#include "float16.h"

// The flag bits this library honours: a minimal build (CCCC_MINIMAL=1) has no
// safety detectors and no debugger engine.
#if CCCC_MINIMAL
#define CCCC_BUILT_FLAGS                                                       \
    (~(uint32_t)(CCCC_SAFETY_DETECTORS | CCCC_ENABLE_DEBUGGER))
#else
#define CCCC_BUILT_FLAGS (~(uint32_t)0)
#endif

#include <fenv.h> // for feraiseexcept(FE_INVALID) in cccc_f64_to_i64/cccc_f32_to_i64

#ifndef __has_include
#define __has_include(x) 0
#endif

#if __has_include(<stdnoreturn.h>)
#include <stdnoreturn.h>
#else
#define noreturn
#endif

// __attribute__ is a keyword under the GNU family (gcc/clang), never a
// predefined macro, so the old `#ifndef __attribute__` guard here never
// fired -- the strip below was unconditional. Under a *real* gcc that
// mattered: it deleted the __gnu_inline__ out of Darwin's __header_inline /
// glibc's __extern_inline (`extern __inline __attribute__((__gnu_inline__))`),
// leaving a bare `extern __inline` -- a C99 external definition under
// -std=c23 -- so every TU reaching <ctype.h> emitted all 53 ctype/wctype
// helpers and cccc build's own link died on duplicate symbols. Clang
// was never affected: its __header_inline resolves to plain `inline`, so
// there was nothing for the strip to break. The strip only exists for
// compilers with no __attribute__ support at all; keep it for those alone.
#if !defined(__GNUC__) && !defined(__clang__)
#define __attribute__(x)
#endif

// Value of the stack and heap canaries (--safety=stack-canaries,heap-canaries).
#define STACK_CANARY 0xDEADBEEFCAFEBABELL

// A function whose body is emitted only when something calls it: `static
// inline`, or a GNU `extern inline` definition (see Obj.is_gnu_inline).
static inline bool obj_is_inline_only(const Obj *fn) {
    return (fn->is_static && fn->is_inline) || fn->is_gnu_inline;
}
