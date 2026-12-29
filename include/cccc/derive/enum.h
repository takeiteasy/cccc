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
 * @file derive/enum.h
 * @brief The names of enum constants as text, and back.
 *
 * | Mark | Defines, for an enum `E` |
 * |---|---|
 * | `@to_string` | `const char *E_to_string(E a)`, `NULL` for a value without a name |
 * | `@from_string` | `int E_from_string(const char *a, E *b)`, 0 on success |
 *
 * `@text` stands for both. In comptime code, `EnumToString` and `EnumFromString` build the same bodies.
 */

#ifndef __CCCC_DERIVE_ENUM_H
#define __CCCC_DERIVE_ENUM_H

#include <cccc/derive/common.h>
#ifdef __CCCC__
#pragma cccc comptime begin
#endif

// Statements that return the name of the constant `value` equals, as a string,
// or NULL. The first name counts when several constants have the same value.
[[cccc::comptime]]
Node *EnumToString(Type *type, Node *value) {
    if (TypeKind(type) != TK_ENUM)
        MacroErrorAt(value, "EnumToString: the type is not an enum");
    struct __cccc_derive g = {0};
    __cccc_put(&g, "{ switch ($1) {");
    for (int i = 0; i < EnumValueCount(type); i++) {
        bool seen = false;
        for (int j = 0; j < i && !seen; j++)
            seen = EnumValue(type, j) == EnumValue(type, i);
        if (!seen)
            __CCCC_PUT(&g, "case %s: return \"%s\";", __cccc_enum_value(type, i),
                       EnumValueName(type, i));
    }
    __cccc_put(&g, "default: return 0; } }");
    return Quote(g.text, value);
}

// Statements that store the constant named by the string `text` in the enum
// `target` points to and return 0, or return 1.
[[cccc::comptime]]
Node *EnumFromString(Type *type, Node *text, Node *target) {
    if (TypeKind(type) != TK_ENUM)
        MacroErrorAt(text, "EnumFromString: the type is not an enum");
    struct __cccc_derive g = {0};
    __cccc_put(&g, "{ const char *__cccc_s = $1; __typeof__($2) __cccc_to = $2;");
    for (int i = 0; i < EnumValueCount(type); i++)
        __CCCC_PUT(&g, "if (!__builtin_strcmp(__cccc_s, \"%s\"))"
                       "  { *__cccc_to = (__typeof__(*__cccc_to))%s; return 0; }",
                   EnumValueName(type, i), __cccc_enum_value(type, i));
    __cccc_put(&g, "return 1; }");
    return Quote(g.text, text, target);
}

// The function `E_<mark>` for the enum a mark is on, without its parameters.
[[cccc::comptime]]
Obj *__cccc_enum_function(AttrTarget *target, const char *mark, Type *result) {
    Type *type = AttrTargetType(target);
    if ((AttrTargetKind(target) != ATTR_TARGET_TYPE &&
         AttrTargetKind(target) != ATTR_TARGET_TYPEDEF) ||
        !type || TypeKind(type) != TK_ENUM || !AttrTargetName(target))
        MacroErrorAt(0, "@%s needs an enum with a name", mark);
    if (!EnumValueCount(type))
        MacroErrorAt(0, "@%s: '%s' has no constants here; mark its definition",
                     mark, AttrTargetName(target));
    return MakeFunction(__cccc_format("%s_%s", AttrTargetName(target), mark),
                        result);
}

[[cccc::comptime]]
void __cccc_enum_to_string(AttrTarget *target) {
    Obj *fn = __cccc_enum_function(target, "to_string",
                                   MakePointer(MakeConst(GetType("char"))));
    FnAddParam(fn, "a", AttrTargetType(target));
    AddAttribute(fn, "gnu::weak");
    PublishNode(fn);
    WithFn(fn) {
        FnSetBody(fn, EnumToString(AttrTargetType(target), MakeParamRef(fn, "a")));
    }
}

[[cccc::comptime]]
void __cccc_enum_from_string(AttrTarget *target) {
    Obj *fn = __cccc_enum_function(target, "from_string", GetType("int"));
    FnAddParam(fn, "a", __cccc_unkept(MakePointer(MakeConst(GetType("char")))));
    FnAddParam(fn, "b", __cccc_unkept(MakePointer(AttrTargetType(target))));
    AddAttribute(fn, "gnu::weak");
    PublishNode(fn);
    WithFn(fn) {
        FnSetBody(fn, EnumFromString(AttrTargetType(target),
                                     MakeParamRef(fn, "a"),
                                     MakeParamRef(fn, "b")));
    }
}

#ifdef __CCCC__
#pragma cccc comptime end
#endif
// The marks themselves.
#include <cccc/derive/text.h>

#endif // __CCCC_DERIVE_ENUM_H
