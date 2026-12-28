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
 * @file ownership.h
 * @brief The marks checked pointers and the borrow checker share.
 *
 * | Mark | Meaning |
 * |---|---|
 * | `@owned` | this pointer has to be freed, or handed on |
 * | `@owned(n)` | the same, for a member that points to `n` elements |
 * | `@content`, `@content(n)` | what this member points to is part of the value |
 * | `@nullable` | this pointer may be null |
 * | `@noescape` | this parameter is not kept after the call |
 * | `@from(v)` | this result points into the argument `v`, or what it owns |
 * | `@unsafe` | a function or block whose rules cannot be proven |
 *
 * <cccc/checked.h>, <cccc/borrow.h> and <cccc/derive.h> include it.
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

// The `n` of `@owned(n)` and `@content(n)`: an integer member of the same struct.
[[cccc::comptime]] void __cccc_check_length(AttrTarget *target,
                                            const char *attribute) {
    if (!VarargCount())
        return;
    const char *name = __cccc_target_name(target);
    Node       *arg  = VarargAt(0);
    if (AttrTargetKind(target) != ATTR_TARGET_MEMBER)
        MacroErrorAt(arg, "'%s': only a member takes a length, @%s(n)", name,
                     attribute);
    if (VarargCount() > 1)
        MacroErrorAt(VarargAt(1), "'%s': @%s takes one length", name, attribute);
    if (StringLiteralValue(arg))
        MacroErrorAt(arg, "'%s': write the length without quotes, @%s(%s)",
                     name, attribute, StringLiteralValue(arg));
    const char *length = NodeSiblingName(arg);
    if (!length)
        MacroErrorAt(arg, "'%s': the length in @%s has to be a member of the "
                          "same struct",
                     name, attribute);
    Member *member = StructMemberFind(AttrTargetOwner(target), length);
    int     kind   = member ? TypeKind(MemberType(member)) : TK_INT;
    if ((kind < TK_CHAR || kind > TK_LONG) && kind != TK_ENUM)
        MacroErrorAt(arg, "'%s': the length '%s' is not an integer", name,
                     length);
}

[[cccc::comptime(attribute("owned"))]] void __cccc_owned(AttrTarget *target, ...) {
    __cccc_need_pointer(target, "owned");
    __cccc_check_length(target, "owned");
}

[[cccc::comptime(attribute("content"))]] void
__cccc_content(AttrTarget *target, ...) {
    const char *name = __cccc_target_name(target);
    if (AttrTargetKind(target) != ATTR_TARGET_MEMBER)
        MacroErrorAt(0, "'%s': @content is for members", name);
    __cccc_need_pointer(target, "content");
    if (MemberHasAttr(AttrTargetMember(target), "owned"))
        MacroErrorAt(0, "'%s': @owned already implies @content", name);
    __cccc_check_length(target, "content");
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
