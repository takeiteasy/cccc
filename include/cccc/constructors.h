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
 * @file constructors.h
 * @brief Construct a struct or union as `vec2(3, 4)`.
 *
 * | Form | Meaning |
 * |---|---|
 * | `T(1, .z = 3)` | a `T` with these members, the others from their defaults |
 * | `int y = 0;` or `int y @default(0);` in a struct | the default of a member |
 * | `@ctor T make(int a);` | `T(...)` calls `make` instead |
 *
 * Includes `<cccc/arguments.h>`, whose rules the arguments follow.
 */

#ifndef __CCCC_CONSTRUCTORS_H
#define __CCCC_CONSTRUCTORS_H

#include <cccc/arguments.h>
#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <cccc/reflection.h>

// The compiler builds the values; this name tells it the header is included.
[[cccc::comptime(attribute("ctor"), tokens, before_body)]] void
__cccc_constructor(AttrTarget *target) {
    TokCursor *at = TokOpen(AttrTargetToken(target));
    if (AttrTargetKind(target) == ATTR_TARGET_TYPE ||
        AttrTargetKind(target) == ATTR_TARGET_TYPEDEF)
        TokError(at, "@ctor marks a function that returns the type; a struct "
                     "or union needs no mark");
    if (AttrTargetKind(target) != ATTR_TARGET_FUNCTION)
        TokError(at, "@ctor needs a function");
    if (AttrTargetTokens(target))
        TokError(at, "@ctor takes no arguments");
    RegisterConstructor(AttrTargetObj(target));
}

#endif
