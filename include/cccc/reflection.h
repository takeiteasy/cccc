/*
 CCCC: Comprehensiev C Compensation Compiler - Comptime Reflection API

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
 * @file reflection.h
 * @brief Reflection and AST Construction API for CCCC Comptime Functions
 *
 * This header provides APIs for:
 * - Type introspection and lookup
 * - Enum reflection
 * - Struct/union member introspection
 * - AST node construction (literals, expressions, statements)
 * - Global variable generation (GlobalVar*)
 * - Function-building context (WithFn)
 *
 * ## Return-value model
 *
 * A comptime function's returned Node* is **the node spliced at the call
 * site**, replacing the invocation.  Top-level definitions (functions, globals)
 * are
 * **side effects** — injected into the program regardless of the return value.
 *
 *  - **Expression position** (e.g. `int x = my_macro();`): the function must
 *    return a non-NULL node.  Returning NULL is an error.
 *
 *  - **Declaration position** (bare `my_macro();` at file scope): there is no
 *    expression to replace.  Returning NULL — or declaring the function
 *    `void` — is legal and means "I only emitted definitions."
 *
 * Declare a definition-only function with a `void` return type for clarity:
 * @code
 * [[cccc::comptime]]
 * void emit_helpers(void) {
 *     Obj *fn = MakeFunction("helper", GetType("int"));
 *     WithFn(fn) {
 *         FnSetBody(fn, Quote("return 42;"));
 *     }
 *     PublishNode(fn);
 *     // no return needed
 * }
 * emit_helpers();
 * @endcode
 *
 * A void comptime function used in expression position is a compile error.
 *
 * ## Usage
 *
 * A comptime file includes it with
 * `#include <cccc/reflection.h>`. It is the umbrella over
 * the parts in cccc/comptime/ (handles, tokens, diag, types, ast, gen, macro),
 * which can be included on their own. Its text is a comptime block, so none
 * of it reaches the runtime unit.
 * Functions that need VM context read it internally from a process-global
 * set by the compiler for the duration of macro execution -- macro authors
 * never see or pass a VM object.
 *
 * ## Example (expression comptime function)
 *
 * @code
 * [[cccc::comptime]]
 * Node *make_const_5(void) {
 *     return MakeIntLiteral(5);
 * }
 *
 * int main(void) {
 *     int x = make_const_5();  // x == 5
 *     return 0;
 * }
 * @endcode
 */

#ifndef CCCC_REFLECTION_H
#define CCCC_REFLECTION_H

#ifdef __CCCC__
#pragma cccc comptime
#endif

#include "comptime/handles.h"
#include "comptime/tokens.h"
#include "comptime/diag.h"
#include "comptime/types.h"
#include "comptime/ast.h"
#include "comptime/gen.h"
#include "comptime/macro.h"

#endif // CCCC_REFLECTION_H
