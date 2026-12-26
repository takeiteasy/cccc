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
 * @file ownership.h
 * @brief The marks checked pointers and the borrow checker share.
 *
 * | Mark | Meaning |
 * |---|---|
 * | `@owned` | this pointer has to be freed, or handed on |
 * | `@nullable` | this pointer may be null |
 * | `@noescape` | this parameter is not kept after the call |
 * | `@from(v)` | this result points into the argument `v`, or what it owns |
 * | `@unsafe` | a function or block whose rules cannot be proven |
 *
 * <cccc/checked.h> and <cccc/borrow.h> include it.
 */

#ifndef __CCCC_OWNERSHIP_H
#define __CCCC_OWNERSHIP_H

#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <cccc/reflection.h>

// What messages call `target`; a parameter or type name may have no name.
[[cccc::comptime]] const char *__cccc_target_name(AttrTarget *target) {
    const char *name = AttrTargetName(target);
    return name ? name : "(unnamed)";
}

[[cccc::comptime]] void __cccc_need_pointer(AttrTarget *target,
                                            const char *attribute) {
    if (AttrTargetKind(target) == ATTR_TARGET_FUNCTION)
        MacroErrorAt(0, "'%s': write a return value's @%s after the '*'",
                     __cccc_target_name(target), attribute);
    Type *type = AttrTargetType(target);
    if (!type || (TypeKind(type) != TK_PTR &&
                  (TypeKind(type) != TK_BLOCK || strcmp(attribute, "nullable"))))
        MacroErrorAt(0, "'%s': @%s needs a pointer",
                     __cccc_target_name(target), attribute);
}

[[cccc::comptime(attribute("owned"))]] void __cccc_owned(AttrTarget *target, ...) {
    __cccc_need_pointer(target, "owned");
}

[[cccc::comptime(attribute("nullable"))]] void
__cccc_nullable(AttrTarget *target) {
    __cccc_need_pointer(target, "nullable");
}

[[cccc::comptime(attribute("noescape"))]] void
__cccc_noescape(AttrTarget *target) {
    __cccc_need_pointer(target, "noescape");
    if (AttrTargetKind(target) != ATTR_TARGET_PARAM)
        MacroErrorAt(0, "'%s': @noescape is for parameters",
                     __cccc_target_name(target));
}

// `@from()` points into none of the arguments. For a struct result it is written
// on the function.
[[cccc::comptime(attribute("from"))]] void __cccc_from(AttrTarget *target, ...) {
    if (AttrTargetKind(target) == ATTR_TARGET_FUNCTION) {
        int kind = TypeKind(TypeReturnType(AttrTargetType(target)));
        if (kind == TK_STRUCT || kind == TK_UNION)
            return;
    }
    __cccc_need_pointer(target, "from");
    if (AttrTargetKind(target) != ATTR_TARGET_RETURN)
        MacroErrorAt(0, "'%s': @from is for a function's result",
                     __cccc_target_name(target));
}

[[cccc::comptime(region("unsafe", "unsafe"))]] void
__cccc_unsafe(AttrTarget *target) {
}

#endif // __CCCC_OWNERSHIP_H
