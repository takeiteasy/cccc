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
 * @file derive/dump.h
 * @brief Printing structs: `Item { id = 1, color = GREEN, name = "ann" }`.
 *
 * | Mark | Defines, for a struct `T` |
 * |---|---|
 * | `@dump` | `void T_dump(const T *a, FILE *out)`, `a.dump(out)` |
 * | `@dump_skip` | on a member: left out |
 */

#ifndef __CCCC_DERIVE_DUMP_H
#define __CCCC_DERIVE_DUMP_H

#include <cccc/derive/common.h>
#ifdef __CCCC__
#pragma cccc comptime
#endif

#pragma cccc emit begin
// `c` as it is written in a string literal.
[[gnu::weak]]
const char *__cccc_escape(char out[5], char c) {
    const char    *names = "\"\"\\\\\nn\tt\rr";
    unsigned char  u     = (unsigned char)c;
    out[0] = '\\';
    out[2] = 0;
    for (int i = 0; names[i]; i += 2)
        if (c == names[i]) {
            out[1] = names[i + 1];
            return out;
        }
    if (u < 32 || u == 127) {
        out[1] = (char)('0' + (u >> 6));
        out[2] = (char)('0' + (u >> 3 & 7));
        out[3] = (char)('0' + (u & 7));
        out[4] = 0;
    } else {
        out[0] = c;
        out[1] = 0;
    }
    return out;
}
#pragma cccc emit end

[[cccc::comptime]]
void __cccc_dump_text(struct __cccc_derive *g, const char *text) {
    __CCCC_PUT(g, "fputs(\"%s\", $2);", text);
}

[[cccc::comptime]]
void __cccc_dump_enum(struct __cccc_derive *g, Type *type, const char *a) {
    const char *as = TypeIsUnsigned(type) ? "unsigned long long" : "long long";
    __CCCC_PUT(g, "{ %s v = (%s)%s;", as, as, a);
    for (int i = 0; i < EnumValueCount(type); i++)
        __CCCC_PUT(g, "if (v == %s) fputs(\"%s\", $2); else ",
                   __cccc_enum_value(type, i), EnumValueName(type, i));
    __CCCC_PUT(g, "fprintf($2, \"%s\", v); }",
               TypeIsUnsigned(type) ? "%llu" : "%lld");
}

[[cccc::comptime]]
void __cccc_dump_scalar(struct __cccc_derive *g, Type *type, const char *a,
                        const char *b, const char *name) {
    int         kind = TypeKind(type);
    int         size = TypeSize(type) / 2;
    int         part = kind != TK_COMPLEX ? kind
                       : size > 8         ? TK_LDOUBLE
                       : size == 8        ? TK_DOUBLE
                                          : TK_FLOAT;
    const char *real = part == TK_LDOUBLE  ? "21L"
                       : part == TK_DOUBLE ? "17"
                       : part == TK_FLOAT  ? "9"
                                           : "5";
    const char *as   = part == TK_LDOUBLE ? "long double" : "double";
    if (kind == TK_ENUM && EnumValueCount(type))
        __cccc_dump_enum(g, type, a);
    else if (kind == TK_BOOL)
        __CCCC_PUT(g, "fputs(%s ? \"true\" : \"false\", $2);", a);
    else if (kind == TK_PTR || kind == TK_BLOCK)
        __CCCC_PUT(g, "if (%s) fprintf($2, \"%%p\", (void *)%s);"
                      "else fputs(\"NULL\", $2);",
                   a, a);
    else if (kind == TK_COMPLEX)
        __CCCC_PUT(g, "fprintf($2, \"%%.%sg%%+.%sgi\", %s, %s);", real, real,
                   __cccc_complex_part(type, a, 0),
                   __cccc_complex_part(type, a, 1));
    else if (__cccc_is_real(type))
        __CCCC_PUT(g, "fprintf($2, \"%%.%sg\", (%s)%s);", real, as, a);
    else if (kind == TK_BITINT && TypeSize(type) > 8) {
        int room = TypeSize(type) * 8 / 3 + 3;
        __CCCC_PUT(g, "{ __typeof__(+%s) v = %s; char d[%d]; int k = %d;"
                      "  int below = v < 0; d[k] = 0;"
                      "  do { int r = (int)(v %% 10);"
                      "       d[--k] = (char)('0' + (r < 0 ? -r : r)); v /= 10;"
                      "  } while (v); if (below) d[--k] = '-';"
                      "  fputs(d + k, $2); }",
                   a, a, room, room - 1);
    } else if (TypeIsUnsigned(type))
        __CCCC_PUT(g, "fprintf($2, \"%%llu\", (unsigned long long)%s);", a);
    else
        __CCCC_PUT(g, "fprintf($2, \"%%lld\", (long long)%s);", a);
}

[[cccc::comptime]]
void __cccc_dump_string(struct __cccc_derive *g, const char *a, const char *b,
                        const char *count, bool all) {
    char *more = count && all ? __cccc_format("i < %s", count)
                 : count      ? __cccc_format("i < %s && %s[i]", count, a)
                              : __cccc_format("%s[i]", a);
    __CCCC_PUT(g, "{ char e[5]; fputc('\"', $2);"
                  "  for (long long i = 0; %s; i++)"
                  "    fputs(__cccc_escape(e, %s[i]), $2);"
                  "  fputc('\"', $2); }",
               more, a);
}

[[cccc::comptime]]
bool __cccc_dump_own(struct __cccc_derive *g, Type *type, const char *a,
                     const char *b, const char *name) {
    if (TypeSize(type) < 0) {
        __CCCC_PUT(g, "%s(%s, $2);", name, a);
        return true;
    }
    Obj *own = TypeMethod(type, "dump");
    if (!own || TypeParamCount(ObjType(own)) != 2 ||
        !TypeSame(TypeParamAt(ObjType(own), 1), MakePointer(GetType("FILE"))))
        return false;
    __CCCC_PUT(g, "%s.dump($2);", a);
    return true;
}

[[cccc::comptime]]
void __cccc_dump_enter(struct __cccc_derive *g, const char *a, const char *b,
                       const char *na, const char *nb) {
    __CCCC_PUT(g, "if (!%s) fputs(\"NULL\", $2); else {", a);
}

[[cccc::comptime]]
void __cccc_dump_leave(struct __cccc_derive *g, const char *na,
                       const char *nb) {
    __cccc_put(g, "}");
}

[[cccc::comptime]]
void __cccc_dump_open(struct __cccc_derive *g, const char *type_name) {
    __cccc_dump_text(g, type_name && *type_name
                            ? __cccc_format("%s {", type_name)
                            : "{");
    if (!type_name)
        __cccc_dump_text(g, " ");
}

[[cccc::comptime]]
void __cccc_dump_item(struct __cccc_derive *g, const char *member, bool first) {
    if (member)
        __cccc_dump_text(g, __cccc_format("%s %s = ", first ? "" : ",", member));
    else
        __cccc_dump_text(g, ", ");
}

[[cccc::comptime]]
void __cccc_dump_close(struct __cccc_derive *g) {
    __cccc_dump_text(g, " }");
}

[[cccc::comptime(attribute("dump"))]] void
__cccc_dump(AttrTarget *target) {
    if (!FindType("FILE"))
        MacroErrorAt(0, "@dump needs #include <stdio.h>");
    struct __cccc_derive g = {.mark   = "dump",
                              .skip   = "dump_skip",
                              .scalar = __cccc_dump_scalar,
                              .string = __cccc_dump_string,
                              .own    = __cccc_dump_own,
                              .enter  = __cccc_dump_enter,
                              .leave  = __cccc_dump_leave,
                              .open   = __cccc_dump_open,
                              .item   = __cccc_dump_item,
                              .close  = __cccc_dump_close};
    __cccc_derive_begin(&g, target, GetType("void"),
                        MakePointer(GetType("FILE")), false, 0);
    __cccc_derive_end(&g, target, "", "");
}

#endif // __CCCC_DERIVE_DUMP_H
