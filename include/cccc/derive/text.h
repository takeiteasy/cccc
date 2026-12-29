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
 * @file derive/text.h
 * @brief A struct or an enum constant as text, and back.
 *
 * | Mark | Defines, for a struct `T` |
 * |---|---|
 * | `@to_string` | `size_t T_to_string(const T *a, char *b, size_t c)`, `a.to_string(b, c)`: the text `@dump` prints, and the length all of it needs |
 * | `@from_string` | `long T_from_string(const char *a, T *b)`, `T.from_string(a, &b)`: 0, the position of a mistake counted from 1, or -1 without memory |
 * | `@text` | both |
 *
 * On an enum they define the functions in <cccc/derive/enum.h>.
 */

#ifndef __CCCC_DERIVE_TEXT_H
#define __CCCC_DERIVE_TEXT_H

#include <cccc/derive/dump.h>
#include <cccc/derive/enum.h>
#include <cccc/derive/read.h>
#ifdef __CCCC__
#pragma cccc comptime
#endif

[[cccc::comptime]]
bool __cccc_on_enum(AttrTarget *target) {
    Type *type = AttrTargetType(target);
    return type && TypeKind(type) == TK_ENUM;
}

[[cccc::comptime(attribute("to_string"))]] void
__cccc_to_string(AttrTarget *target) {
    if (__cccc_on_enum(target))
        __cccc_enum_to_string(target);
    else
        __cccc_dump_function(target, false);
}

[[cccc::comptime(attribute("from_string"))]] void
__cccc_from_string(AttrTarget *target) {
    if (__cccc_on_enum(target)) {
        __cccc_enum_from_string(target);
        return;
    }
    struct __cccc_derive g = {
        .mark = "from_string", .pair = "to_string", .skip = "dump_skip"};
    __cccc_read_function(&g, target);
}

[[cccc::comptime(attribute("text"))]] void
__cccc_text(AttrTarget *target) {
    __cccc_to_string(target);
    __cccc_from_string(target);
}

#endif // __CCCC_DERIVE_TEXT_H
