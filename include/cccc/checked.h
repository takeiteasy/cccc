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

// Checked pointers: bounds attributes and the runtime checks they add.
// See docs/checked-pointers.md.

#ifndef __CCCC_CHECKED_H
#define __CCCC_CHECKED_H

// ---- Bounds casts ----------------------------------------------------------

// Macros, so that one cast can be given another's result. Only the call's
// arguments are evaluated: the pointer's other uses are in unevaluated places.
#define __cccc_cast(p, call) ((__typeof__(0 ? (p) : (p)))(call))
#define __cccc_elements(p, n)                                                  \
    ((long long)(n) *                                                          \
     (long long)(0 * sizeof(struct {                                           \
                     _Static_assert(                                           \
                         !__builtin_types_compatible_p(                        \
                             __typeof__(0 ? (p) : (p)), void *),               \
                         "a void pointer has no element size; use the "        \
                         "_byte_count cast");                                  \
                     char c;                                                   \
                 }) +                                                          \
                 sizeof *(p)))

#define assume_byte_count(p, n)                                                \
    __cccc_cast(p, __cccc_assume_bytes((const void *)(p), (long long)(n)))
#define assume_count(p, n) assume_byte_count(p, __cccc_elements(p, n))
#define assume_bounds(p, lo, hi)                                               \
    __cccc_cast(p, __cccc_assume_range((const void *)(p), (const void *)(lo),  \
                                       (const void *)(hi)))
#define dynamic_byte_count(p, n)                                               \
    __cccc_cast(p, __cccc_dyn_bytes((const void *)(p), (long long)(n)))
#define dynamic_count(p, n) dynamic_byte_count(p, __cccc_elements(p, n))
#define dynamic_bounds(p, lo, hi)                                              \
    __cccc_cast(p, __cccc_dyn_range((const void *)(p), (const void *)(lo),     \
                                    (const void *)(hi)))

#include <cccc/checked/runtime.h>
#include <cccc/checked/spelling.h>
#include <cccc/checked/declare.h>
#include <cccc/checked/arrays.h>
#include <cccc/checked/libc.h>
#include <cccc/checked/ranges.h>
#include <cccc/checked/locals.h>
#include <cccc/checked/stores.h>
#include <cccc/checked/kept.h>
#include <cccc/checked/scans.h>
#include <cccc/checked/regions.h>
#include <cccc/checked/statics.h>
#include <cccc/checked/pass.h>

#endif // __CCCC_CHECKED_H
