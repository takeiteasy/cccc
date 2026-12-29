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
 * @file derive/range.h
 * @brief `@range(min, max)` on a member, for the generators that check it.
 */

#ifndef __CCCC_DERIVE_RANGE_H
#define __CCCC_DERIVE_RANGE_H

#include <cccc/derive/common.h>
#ifdef __CCCC__
#pragma cccc comptime
#endif

// What the elements of `type` are, behind arrays and pointers.
[[cccc::comptime]]
Type *__cccc_innermost(Type *type) {
    while (TypeKind(type) == TK_ARRAY || TypeKind(type) == TK_PTR)
        type = TypeBase(type);
    return type;
}

[[cccc::comptime]]
bool __cccc_is_whole(Type *type) {
    int kind = TypeKind(type);
    return (kind > TK_BOOL && kind <= TK_ENUM) || kind == TK_BITINT;
}

// The bound `i` of @range on `m`, a whole number.
[[cccc::comptime]]
long long __cccc_bound(Member *m, int i) {
    long long          value = 0;
    unsigned long long large = 0;
    Node              *given = MemberAttrArg(m, "range", i);
    if (ConstIntValue(given, &value))
        return value;
    ConstUIntValue(given, &large);
    return (long long)large;
}

// A condition: the number `a` of `type`, in the member being handled, is not in its
// @range. NULL if it has none. With `side`, only below it (-1) or above it (1).
[[cccc::comptime]]
char *__cccc_out_of_range(struct __cccc_derive *g, Type *type, const char *a,
                          bool bits, int side) {
    Member *m = g->member;
    if (!m || !MemberHasAttr(m, "range"))
        return 0;
    char *cast = __cccc_cast_like(a, bits);
    if (__cccc_is_real(type)) {
        g->extra = realloc(g->extra, (g->extras + 2) * sizeof *g->extra);
        for (int i = 0; i < 2; i++)
            g->extra[g->extras++] = CopyNode(MemberAttrArg(m, "range", i));
        // NaN is below.
        char *below = __cccc_format("!(%s >= %s($%d))", a, cast, g->extras + 2);
        char *above = __cccc_format("%s > %s($%d)", a, cast, g->extras + 3);
        return side < 0   ? below
               : side > 0 ? above
                          : __cccc_format("(%s || %s)", below, above);
    }
    bool        without = TypeIsUnsigned(type);
    const char *as      = TypeSize(type) > 8 ? cast
                          : without          ? "(unsigned long long)"
                                             : "(long long)";
    long long low   = __cccc_bound(m, 0);
    char     *below = without && !low
                          ? "0"
                          : __cccc_format("%s%s < %s%s", as, a, as,
                                          __cccc_whole(low, without));
    char     *above = __cccc_format("%s%s > %s%s", as, a, as,
                                    __cccc_whole(__cccc_bound(m, 1), without));
    return side < 0   ? below
           : side > 0 ? above
                      : __cccc_format("(%s || %s)", below, above);
}

// Whether a value of `type` holds a member with @range. `inside` are the structs
// around it.
[[cccc::comptime]]
bool __cccc_type_has_range(Type *type, Type **inside, int depth);

[[cccc::comptime]]
bool __cccc_has_range(Member *m, Type **inside, int depth) {
    if (MemberHasAttr(m, "range"))
        return true;
    Type *type = MemberType(m);
    if (MemberHasAttr(m, "owned") || MemberHasAttr(m, "content"))
        type = TypeBase(type);
    return __cccc_type_has_range(type, inside, depth);
}

[[cccc::comptime]]
bool __cccc_type_has_range(Type *type, Type **inside, int depth) {
    while (TypeKind(type) == TK_ARRAY || __cccc_is_followed(type))
        type = TypeBase(type);
    if (!__cccc_is_record(type) || TypeSize(type) < 0 || depth == 32)
        return false;
    for (int i = 0; i < depth; i++)
        if (TypeSame(inside[i], type))
            return false;
    inside[depth] = type;
    for (int i = 0; i < StructMemberCount(type); i++)
        if (__cccc_has_range(StructMemberAt(type, i), inside, depth + 1))
            return true;
    return false;
}

[[cccc::comptime(attribute("range"))]] void
__cccc_range(AttrTarget *target, ...) {
    __cccc_skip_mark(target, "range");
    Member     *m    = AttrTargetMember(target);
    const char *name = AttrTargetName(target);
    int         ends = 0;
    for (int i = 0; i < MemberAttrCount(m); i++)
        if (!strcmp(MemberAttrNameAt(m, i), "range"))
            ends += MemberAttrArgCountAt(m, i) == 2 ? 2 : 1;
    if (ends != 2 || MemberAttrArgCount(m, "range") != 2)
        MacroErrorAt(0, "'%s' takes one @range(min, max)", name);
    Node *min = MemberAttrArg(m, "range", 0), *max = MemberAttrArg(m, "range", 1);
    Type       *type = __cccc_innermost(MemberType(m));
    bool        real = __cccc_is_real(type);
    if ((!real && !__cccc_is_whole(type)) || TypeIsAtomic(type) ||
        TypeIsVector(type) || TypeIsVector(MemberType(m)))
        MacroErrorAt(min, "'%s': @range is for numbers and enums, arrays of them "
                          "and pointers to them",
                     name);
    if (type != MemberType(m) && __cccc_is_text(type))
        MacroErrorAt(min, "'%s': @range is not for text", name);

    Node              *given[] = {min, max};
    long long          bound[2];
    bool               large[2]; // needs all 64 bits
    unsigned long long value;
    if (real) {
        long long ordered;
        if (!ConstIntValue(Quote("($1) <= ($2)", CopyNode(min), CopyNode(max)),
                           &ordered))
            MacroErrorAt(min, "'%s': @range needs two constants", name);
        if (!ordered)
            MacroErrorAt(min, "'%s': the @range ends before it starts", name);
        return;
    }

    int bits = MemberIsBitfield(m)         ? MemberBitfieldWidth(m)
               : TypeKind(type) == TK_BITINT ? TypeBitWidth(type)
                                             : TypeSize(type) * 8;
    bool without = TypeIsUnsigned(type);
    for (int i = 0; i < 2; i++) {
        if (NodeType(given[i]) && __cccc_is_real(NodeType(given[i])))
            MacroErrorAt(given[i], "'%s' is a whole number, so its @range takes "
                                   "whole numbers",
                         name);
        bool plain  = ConstUIntValue(given[i], &value);
        bool listed = ConstIntValue(given[i], &bound[i]);
        if (!plain && !listed)
            MacroErrorAt(given[i], "'%s': @range needs two constants", name);
        if (!listed)
            bound[i] = (long long)value;
        large[i]  = plain && bound[i] < 0;
        bool fits = without ? plain && (bits >= 64 || !(value >> bits))
                            : !large[i] || bits > 64;
        if (!without && bits < 64)
            fits = fits && bound[i] >> (bits - 1) == (bound[i] < 0 ? -1 : 0);
        if (!fits)
            MacroErrorAt(given[i], "'%s' cannot hold this end of its @range", name);
    }
    if (!without && (large[0] || large[1]))
        MacroErrorAt(given[large[1]],
                     "'%s': an end of @range takes 64 bits at most, with the "
                     "sign",
                     name);
    if (without ? (unsigned long long)bound[0] > (unsigned long long)bound[1]
                : bound[0] > bound[1])
        MacroErrorAt(min, "'%s': the @range ends before it starts", name);
}

#endif // __CCCC_DERIVE_RANGE_H
