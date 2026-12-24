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

/*!
 * @file checked.h
 * @brief Checked pointers: bounds attributes, and the checks they add.
 *
 * @code
 * #include <cccc/checked.h>
 *
 * int get(int *p @array @count(n), int n, int i) {
 *     return p[i];    // traps unless 0 <= i < n
 * }
 * @endcode
 *
 * | Attribute | Meaning |
 * |---|---|
 * | `@single` | points at one object |
 * | `@array` | points into an array |
 * | `@ntarray` | points into an array that ends in a null element |
 * | `@count(n)` | `n` elements from the pointer |
 * | `@byte_count(n)` | `n` bytes from the pointer |
 * | `@bounds(lo, hi)` | from `lo` up to, not including, `hi` |
 * | `@checked`, `@unchecked` | refuse unchecked pointers in a function or block, or allow them again |
 * | `@trusted` | vouches for a function in the `checked-calls` report |
 *
 * An `assume_` cast gives a pointer bounds that are believed. A `dynamic_`
 * cast compares them with what is known of the pointer, and traps when they
 * reach outside it.
 */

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

/*! @brief `p` with a trusted range of `n` bytes. */
#define assume_byte_count(p, n)                                                \
    __cccc_cast(p, __cccc_assume_bytes((const void *)(p), (long long)(n)))
/*! @brief `p` with a trusted range of `n` elements. */
#define assume_count(p, n) assume_byte_count(p, __cccc_elements(p, n))
/*! @brief `p` with a trusted range from `lo` up to `hi`. */
#define assume_bounds(p, lo, hi)                                               \
    __cccc_cast(p, __cccc_assume_range((const void *)(p), (const void *)(lo),  \
                                       (const void *)(hi)))
/*! @brief `p` with a range of `n` bytes; traps unless `p` has that many. */
#define dynamic_byte_count(p, n)                                               \
    __cccc_cast(p, __cccc_dyn_bytes((const void *)(p), (long long)(n)))
/*! @brief `p` with a range of `n` elements; traps unless `p` has that many. */
#define dynamic_count(p, n) dynamic_byte_count(p, __cccc_elements(p, n))
/*! @brief `p` with a range from `lo` up to `hi`; traps unless `p`'s own range
 *  covers it. */
#define dynamic_bounds(p, lo, hi)                                              \
    __cccc_cast(p, __cccc_dyn_range((const void *)(p), (const void *)(lo),     \
                                    (const void *)(hi)))

#include <cccc/ownership.h>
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
