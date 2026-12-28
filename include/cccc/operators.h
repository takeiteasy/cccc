/*
 CCCC: Comprehensive C Compiler Companion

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
 * @file operators.h
 * @brief Turns on `[[cccc::operator(...)]]` and defines `<=>`.
 *
 * | Written | Meaning |
 * |---|---|
 * | `a <=> b` | -1, 0 or 1 as `a` is below, equal to or above `b` |
 * | `@operator("+")` | the function is `a + b` for the struct or union it takes |
 * | `@operator("**.", infix, above("*"))` | the function is called as `a **. b` |
 */

#ifndef __CCCC_OPERATORS_H
#define __CCCC_OPERATORS_H

#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <cccc/reflection.h>

[[cccc::comptime]]
static int __cccc_is_struct(Node *n) {
    Type *t = NodeType(n);
    return t && (TypeKind(t) == TK_STRUCT || TypeKind(t) == TK_UNION);
}

// The compiler reads the definitions; this name tells it the header is included.
[[cccc::comptime(operator("<=>", infix, 100, none))]] Node *
__cccc_threeway(Node *a, Node *b) {
    a = MacroExpand(a);
    b = MacroExpand(b);
    if (NodeIsConstant(a) && NodeIsConstant(b))
        return Quote("($1 > $2) - ($1 < $2)", a, b);
    // What a comptime call expanded to: a function of yours compares it.
    if (__cccc_is_struct(a) || __cccc_is_struct(b))
        return Quote("$1 <=> $2", a, b);
    return Quote("({ __auto_type __a = $1; __auto_type __b = $2;"
                 "   (__a > __b) - (__a < __b); })",
                 a, b);
}

#endif
