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
 * @file derive/validate.h
 * @brief Checking that the numbers in a struct are in range.
 *
 * | Mark | Defines, for a struct `T` |
 * |---|---|
 * | `@validate` | `const char *T_validate(const T *a)`, `a.validate()`: the first member that is out of range, as `"inner.level"`, or `NULL` |
 * | `@clamp` | `void T_clamp(T *a)`, `a.clamp()`: moves each member to the nearest end of its range |
 * | `@range(min, max)` | on a member: the values it may have, both ends included |
 * | `@skip("validate")` | on a member: left out of both |
 *
 * Reading a struct as JSON, text or bytes, and setting a member with `@setters`,
 * check `@range` too.
 */

#ifndef __CCCC_DERIVE_VALIDATE_H
#define __CCCC_DERIVE_VALIDATE_H

#include <cccc/derive/range.h>
#ifdef __CCCC__
#pragma cccc comptime
#endif

// The method `g->mark` of `type`. The struct the function is for may get it later.
[[cccc::comptime]]
Obj *__cccc_validate_method(struct __cccc_derive *g, Type *type) {
    return TypeSame(type, g->walked[0]) ? TypeMethodSoFar(type, g->mark)
                                        : TypeMethod(type, g->mark);
}

[[cccc::comptime]]
bool __cccc_validate_wants(struct __cccc_derive *g, Member *m) {
    Type *inside[32];
    if (__cccc_has_range(m, inside, 0))
        return true;
    Type *type = MemberType(m);
    if (MemberHasAttr(m, "owned") || MemberHasAttr(m, "content"))
        type = TypeBase(type);
    while (TypeKind(type) == TK_ARRAY || __cccc_is_followed(type))
        type = TypeBase(type);
    if (!__cccc_is_record(type))
        return false;
    if (TypeSize(type) < 0 || TypeSame(type, g->walked[0]))
        return true;
    if (__cccc_validate_method(g, type))
        return true;
    // Anything inside with a function of its own.
    for (int i = 0; i < g->depth; i++)
        if (TypeSame(type, g->walked[i]))
            return false;
    if (g->depth == 32)
        return false;
    g->walked[g->depth++] = type;
    bool wants = false;
    for (int i = 0; i < StructMemberCount(type) && !wants; i++)
        wants = !__cccc_skips(StructMemberAt(type, i), g->skip) &&
                __cccc_validate_wants(g, StructMemberAt(type, i));
    g->depth--;
    return wants;
}

// `name` is out of range when `condition` holds.
[[cccc::comptime]]
void __cccc_validate_bad(struct __cccc_derive *g, const char *condition,
                         const char *name) {
    if (g->refuse)
        __CCCC_PUT(g, "if (%s) { %s }", condition, g->refuse);
    else
        __CCCC_PUT(g, "if (%s) return \"%s\";", condition, name);
}

[[cccc::comptime]]
bool __cccc_validate_own(struct __cccc_derive *g, Type *type, const char *a,
                         const char *b, const char *name) {
    if (g->changes && TypeIsConst(type))
        MacroErrorAt(g->site, "@clamp: '%s' is const; mark it @skip(\"validate\")",
                     g->called);
    if (TypeSize(type) < 0) {
        // `name` is its function, which comes with its definition.
        char *call = __cccc_format("%s(%s)", name, a);
        if (g->changes)
            __CCCC_PUT(g, "%s;", call);
        else
            __cccc_validate_bad(g, call, g->called);
        return true;
    }
    Obj *own = __cccc_validate_method(g, type);
    if (!own)
        return false;
    if (g->changes) {
        __CCCC_PUT(g, "%s.clamp();", a);
        return true;
    }
    Type *result = TypeReturnType(ObjType(own));
    if (TypeKind(result) != TK_PTR || !__cccc_is_text(TypeBase(result)) ||
        TypeParamCount(ObjType(own)) != 1)
        MacroErrorAt(g->site,
                     "@validate: '%s' is a '%s', whose own 'validate' (%s) has to "
                     "return a const char *, NULL when all is well",
                     name, TypeName(type), ObjName(own));
    // The members of a generated one are walked, for their whole names, unless the
    // struct leads back to itself.
    bool around = false;
    for (int i = 0; i < g->depth; i++)
        around |= TypeSame(type, g->walked[i]);
    if (!around && TypeStaticMethod(type, "__cccc_validate"))
        return false;
    __cccc_validate_bad(g, __cccc_format("%s.validate()", a), name);
    return true;
}

[[cccc::comptime]]
void __cccc_validate_scalar(struct __cccc_derive *g, Type *type, const char *a,
                            const char *b, const char *name) {
    if (TypeKind(type) == TK_PTR)
        MacroErrorAt(g->site,
                     "@%s: '%s' has a @range but nothing says that what it points "
                     "to is part of the value; mark it @owned or @content",
                     g->mark, name);
    bool bits = MemberIsBitfield(g->member);
    if (!g->changes) {
        __cccc_validate_bad(g, __cccc_out_of_range(g, type, a, bits, 0), name);
        return;
    }
    if (TypeIsConst(type))
        MacroErrorAt(g->site, "@clamp: '%s' is const; mark it @skip(\"validate\")",
                     name);
    for (int side = -1; side <= 1; side += 2) {
        __CCCC_PUT(g, "if (%s) %s = ", __cccc_out_of_range(g, type, a, bits, side),
                   a);
        if (__cccc_is_real(type))
            __CCCC_PUT(g, "%s($%d);", __cccc_cast_like(a, bits),
                       side < 0 ? g->extras + 2 : g->extras + 3);
        else
            __CCCC_PUT(g, "%s%s;", __cccc_cast_like(a, bits),
                       __cccc_whole(__cccc_bound(g->member, side > 0),
                                    TypeIsUnsigned(type)));
    }
}

[[cccc::comptime]]
void __cccc_validate_enter(struct __cccc_derive *g, const char *a, const char *b,
                           const char *na, const char *nb) {
    __CCCC_PUT(g, "if (%s) {", a);
}

[[cccc::comptime]]
void __cccc_validate_leave(struct __cccc_derive *g, const char *na,
                           const char *nb) {
    __cccc_put(g, "}");
}

[[cccc::comptime]]
void __cccc_validate_function(AttrTarget *target, bool changes) {
    struct __cccc_derive g = {.mark    = changes ? "clamp" : "validate",
                              .skip    = "validate",
                              .changes = changes,
                              .wants   = __cccc_validate_wants,
                              .scalar  = __cccc_validate_scalar,
                              .own     = __cccc_validate_own,
                              .enter   = __cccc_validate_enter,
                              .leave   = __cccc_validate_leave};
    __cccc_derive_begin(&g, target,
                        changes ? GetType("void")
                                : MakePointer(MakeConst(GetType("char"))),
                        0, true, 0);
    if (!changes)
        RegisterStaticMethod(g.fn, AttrTargetType(target), "__cccc_validate");
    __cccc_derive_end(&g, target, "", changes ? "" : "return 0;");
}

[[cccc::comptime(attribute("validate"))]] void
__cccc_validate(AttrTarget *target) {
    __cccc_validate_function(target, false);
}

[[cccc::comptime(attribute("clamp"))]] void
__cccc_clamp(AttrTarget *target) {
    __cccc_validate_function(target, true);
}

#endif // __CCCC_DERIVE_VALIDATE_H
