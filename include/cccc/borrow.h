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
 * @file borrow.h
 * @brief Finds use after free, double free and leaks when compiling.
 *
 * @code
 * #include <cccc/borrow.h>
 * #include <stdlib.h>
 *
 * int first(int n) {
 *     int *p = malloc(n * sizeof *p);
 *     if (!p)
 *         return -1;
 *     if (n > 5)
 *         return 0;    // error: 'p' is not freed before this return
 *     free(p);
 *     return p[0];     // error: 'p' is used after it was freed
 * }
 * @endcode
 *
 * Only certain bugs are reported, except in code marked `@borrowed`, where
 * what cannot be proven is an error too. Nothing is added to the program.
 */

#ifndef __CCCC_BORROW_H
#define __CCCC_BORROW_H

#include <cccc/ownership.h>
#include <cccc/borrow/flow.h>
#include <cccc/borrow/calls.h>
#include <cccc/borrow/build.h>
#include <cccc/borrow/solve.h>
#include <cccc/borrow/pass.h>

#endif // __CCCC_BORROW_H
