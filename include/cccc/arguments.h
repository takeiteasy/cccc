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
 * @file arguments.h
 * @brief Keyed arguments and parameter defaults: `f(1, .c = 3)`.
 *
 * | Form | Meaning |
 * |---|---|
 * | `f(.name = value)` | the argument of the parameter `name` |
 * | `int b @default(41)` | the argument of a call that leaves `b` out |
 *
 * A default may name earlier parameters and anything at file scope.
 */

#ifndef __CCCC_ARGUMENTS_H
#define __CCCC_ARGUMENTS_H

#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <cccc/reflection.h>

// The compiler fills in the calls; this name tells it the header is included.
[[cccc::comptime(attribute("default"), tokens)]] void
__cccc_default_argument(AttrTarget *target) {
    TokCursor *at = TokOpen(AttrTargetToken(target));
    if (AttrTargetKind(target) == ATTR_TARGET_MEMBER)
        TokError(at, "@default on a struct member is not supported yet");
    if (AttrTargetKind(target) != ATTR_TARGET_PARAM)
        TokError(at, "@default needs a parameter");
}

#endif
