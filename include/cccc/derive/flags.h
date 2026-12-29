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
 * @file derive/flags.h
 * @brief Enums whose constants are bits to combine.
 *
 * `@bitflags` defines, for an enum `E`:
 *
 * | Function | Result |
 * |---|---|
 * | `E E_set(E a, E b)` | `a` with the bits of `b` |
 * | `E E_clear(E a, E b)` | `a` without them |
 * | `E E_toggle(E a, E b)` | `a` with them flipped |
 * | `bool E_has(E a, E b)` | whether `a` has all of them |
 * | `size_t E_format(E a, char *b, size_t c)` | the names, as `R|W`, and the length all of the text needs |
 *
 * `@dump`, `@to_string` and `@to_json` write such an enum by these names, and
 * `@from_string` and `@from_json` read them.
 */

#ifndef __CCCC_DERIVE_FLAGS_H
#define __CCCC_DERIVE_FLAGS_H

#include <cccc/derive/write.h>
#ifdef __CCCC__
#pragma cccc comptime
#endif

// Defines `E_<name>` with `body`. A `buffer` takes the place of the second enum.
[[cccc::comptime]]
void __cccc_flags_function(AttrTarget *target, const char *name, Type *result,
                           const char *body, bool buffer) {
    Type *type = TypeUnqualified(AttrTargetType(target));
    Obj  *fn =
        MakeFunction(__cccc_format("%s_%s", AttrTargetName(target), name), result);
    FnAddParam(fn, "a", type);
    FnAddParam(fn, "b", buffer ? __cccc_unkept(MakePointer(GetType("char")))
                               : type);
    if (buffer)
        FnAddParam(fn, "c", GetType("size_t"));
    AddAttribute(fn, "gnu::weak");
    PublishNode(fn);
    WithFn(fn) {
        Node *given[] = {MakeParamRef(fn, "a"), MakeParamRef(fn, "b"),
                         buffer ? MakeParamRef(fn, "c") : 0};
        FnSetBody(fn, QuoteN(body, given, buffer ? 3 : 2));
    }
}

[[cccc::comptime(attribute("bitflags"))]] void
__cccc_bitflags(AttrTarget *target) {
    Type *type = AttrTargetType(target);
    if ((AttrTargetKind(target) != ATTR_TARGET_TYPE &&
         AttrTargetKind(target) != ATTR_TARGET_TYPEDEF) ||
        !type || TypeKind(type) != TK_ENUM || !AttrTargetName(target))
        MacroErrorAt(0, "@bitflags needs an enum with a name");
    int count = EnumValueCount(type);
    if (!count)
        MacroErrorAt(0, "@bitflags: '%s' has no constants here; mark its "
                        "definition",
                     AttrTargetName(target));
    unsigned long long single = 0;
    for (int i = 0; i < count; i++) {
        unsigned long long value = (unsigned long long)EnumValue(type, i);
        if (!TypeIsUnsigned(type) && EnumValue(type, i) < 0)
            MacroErrorAt(0, "@bitflags: '%s' is negative", EnumValueName(type, i));
        if (!(value & (value - 1)))
            single |= value;
    }
    for (int i = 0; i < count; i++) {
        unsigned long long other =
            (unsigned long long)EnumValue(type, i) & ~single;
        if (other)
            MacroErrorAt(0, "@bitflags: '%s' has the bit 0x%llx, which no constant "
                            "stands for alone",
                         EnumValueName(type, i), other & -other);
    }
    __cccc_flag_enum(type, true);

    const char *body = "{ return (__typeof__($1))((unsigned long long)$1 %s"
                       "(unsigned long long)$2); }";
    __cccc_flags_function(target, "set", TypeUnqualified(type),
                          __cccc_format(body, "| "), false);
    __cccc_flags_function(target, "clear", TypeUnqualified(type),
                          __cccc_format(body, "& ~"), false);
    __cccc_flags_function(target, "toggle", TypeUnqualified(type),
                          __cccc_format(body, "^ "), false);
    __cccc_flags_function(target, "has", GetType("_Bool"),
                          "{ return !(~(unsigned long long)$1 &"
                          "           (unsigned long long)$2); }",
                          false);

    struct __cccc_derive g = {0};
    __cccc_put(&g, "{ __cccc_out o = {.text = $2, .size = $3};"
                   "  unsigned long long v = (unsigned long long)$1;");
    __cccc_write_flags(&g, type, "", true);
    __cccc_put(&g, "return __cccc_put_end(&o); }");
    __cccc_flags_function(target, "format", GetType("size_t"), g.text, true);
}

#endif // __CCCC_DERIVE_FLAGS_H
