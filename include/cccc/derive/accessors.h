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
 * @file derive/accessors.h
 * @brief A function to read and one to write each member.
 *
 * | Mark | Defines, for a member `x` of a struct or union `T` |
 * |---|---|
 * | `@getters` | `X T_get_x(const T *a)`, `a.get_x()` |
 * | `@setters` | `void T_set_x(T *a, X b)`, `a.set_x(b)`; with a `@range` on the member, `bool`: whether `b` is in it and was stored |
 * | `@accessors` | both |
 * | `@skip("accessors")` | on a member: neither |
 *
 * Setting an `@owned` member frees what it had.
 */

#ifndef __CCCC_DERIVE_ACCESSORS_H
#define __CCCC_DERIVE_ACCESSORS_H

#include <cccc/derive/lifecycle.h>
#include <cccc/derive/validate.h>
#ifdef __CCCC__
#pragma cccc comptime
#endif

// `type` whose elements are const.
[[cccc::comptime]]
Type *__cccc_const_of(Type *type) {
    return TypeKind(type) == TK_ARRAY
               ? MakeArray(__cccc_const_of(TypeBase(type)), TypeArrayLen(type))
               : MakeConst(type);
}

// Whether a value of `type` cannot be assigned as a whole.
[[cccc::comptime]]
bool __cccc_is_fixed(Type *type) {
    while (TypeKind(type) == TK_ARRAY) {
        if (TypeArrayLen(type) <= 0)
            return true;
        type = TypeBase(type);
        if (TypeIsAtomic(type))
            return true;
    }
    if (TypeIsConst(type))
        return true;
    int count = __cccc_is_record(type) ? StructMemberCount(type) : 0;
    for (int i = 0; i < count; i++)
        if (__cccc_is_fixed(MemberType(StructMemberAt(type, i))))
            return true;
    return false;
}

// Whether `m` points to an array whose length is a member.
[[cccc::comptime]]
const char *__cccc_accessor_length(struct __cccc_derive *g, Member *m) {
    bool marked = MemberHasAttr(m, "owned") || MemberHasAttr(m, "content");
    return marked || MemberHasAttr(m, "count")
               ? __cccc_length_name(g, m, MemberName(m))
               : 0;
}

// The pointers in `type` that have member `name` as their length; with `all`, those
// that are left out too.
[[cccc::comptime]]
int __cccc_pointers_with(struct __cccc_derive *g, Type *type, const char *name,
                         bool all) {
    int count = 0;
    for (int i = 0; i < StructMemberCount(type); i++) {
        Member *m = StructMemberAt(type, i);
        if (!MemberName(m)) {
            if (__cccc_is_record(MemberType(m)))
                count += __cccc_pointers_with(g, MemberType(m), name, all);
            continue;
        }
        if (!all && __cccc_skips(m, g->skip))
            continue;
        const char *length = __cccc_accessor_length(g, m);
        count += length && !strcmp(length, name);
    }
    return count;
}

// Declares `T_<what>_x` as a method. Its first parameter is the struct.
[[cccc::comptime]]
void __cccc_accessor_begin(struct __cccc_derive *g, const char *what, Member *m,
                           Type *result, Type *self) {
    char *method = __cccc_format("%s_%s", what, MemberName(m));
    if (__cccc_find(g->walked[0], method))
        __CCCC_ERROR(g, "'%s' has a member '%s' already; mark '%s' "
                        "@skip(\"accessors\")",
                     g->mark, g->type_name, method, MemberName(m));
    g->text   = 0;
    g->length = g->room = 0;
    g->loops  = g->extras = 0;
    g->member = m;
    g->called = MemberName(m);
    g->fn     = MakeFunction(__cccc_format("%s_%s", g->type_name, method), result);
    FnAddParam(g->fn, "a", self);
}

[[cccc::comptime]]
void __cccc_accessor_end(struct __cccc_derive *g, const char *what) {
    AddAttribute(g->fn, "gnu::weak");
    PublishNode(g->fn);
    RegisterMethod(g->fn, g->walked[0],
                   __cccc_format("%s_%s", what, MemberName(g->member)));
    __cccc_derive_body(g);
}

[[cccc::comptime]]
void __cccc_getter(struct __cccc_derive *g, Member *m) {
    Type       *type   = MemberType(m);
    const char *before = "";
    Type       *result;
    if (TypeKind(type) == TK_ARRAY)
        result = MakePointer(__cccc_const_of(TypeBase(type)));
    else if (TypeKind(type) == TK_PTR && MemberHasAttr(m, "owned") &&
             !MemberHasAttr(m, "free_with"))
        result = MakePointer(MakeConst(TypeBase(type)));
    else if (__cccc_is_record(type) && __cccc_owns(g, type)) {
        result = MakePointer(MakeConst(type));
        before = "&";
    } else if (TypeKind(type) == TK_PTR)
        result = MakePointer(TypeBase(type));
    else
        result = TypeUnqualified(type);
    __cccc_accessor_begin(g, "get", m, result,
                          __cccc_unkept(MakePointer(MakeConst(g->walked[0]))));
    __CCCC_PUT(g, "{ return %s$1->%s; }", before, MemberName(m));
    __cccc_accessor_end(g, "get");
}

// Frees what the @owned pointer `a` leads to: `count` elements, or one thing when
// that is NULL.
[[cccc::comptime]]
void __cccc_setter_release(struct __cccc_derive *g, const char *a,
                           const char *count) {
    Member *m    = g->member;
    Type   *base = TypeBase(MemberType(m));
    if (MemberHasAttr(m, "free_with")) {
        __CCCC_PUT(g, "if (%s) %s((%s *)%s);", a,
                   ObjName(NodeVarObj(MemberAttrArg(m, "free_with", 0))),
                   TypeKind(base) == TK_VOID
                       ? "void"
                       : __cccc_format("typeof_unqual(*%s)", a),
                   a);
    } else if (TypeSame(base, g->walked[0])) {
        // A mark below may define its destroy.
        char *destroy = __cccc_format("%s_destroy", g->type_name);
        Obj  *own     = TypeMethodSoFar(base, "destroy");
        if (own)
            destroy = ObjName(own);
        else
            __cccc_publish_destroy(g, g->walked[0]);
        if (count) {
            int i = g->loops++;
            __CCCC_PUT(g, "if (%s) for (long long i%d = 0; i%d < %s; i%d++)"
                          "  %s((void *)&%s[i%d]);",
                       a, i, i, count, i, destroy, a, i);
        } else {
            __CCCC_PUT(g, "if (%s) %s((void *)%s);", a, destroy, a);
        }
        __CCCC_PUT(g, "free((void *)%s);", a);
    } else {
        __cccc_release_target(g, base, a, MemberName(m), count);
    }
}

// Whether a member of a value has a range; what it points to is not looked at.
[[cccc::comptime]]
bool __cccc_setter_wants(struct __cccc_derive *g, Member *m) {
    Type *inside[32];
    return __cccc_has_range(m, inside, 0);
}

// Does `refuse` when the value `b` for the member has a number out of range.
[[cccc::comptime]]
void __cccc_setter_check(struct __cccc_derive *g, const char *b,
                         const char *count, const char *refuse) {
    Type *type = MemberType(g->member);
    struct __cccc_derive v = *g;
    v.mark   = "validate";
    v.skip   = "validate";
    v.refuse = refuse;
    v.wants  = __cccc_setter_wants;
    v.scalar = __cccc_validate_scalar;
    v.own    = __cccc_validate_own;
    v.enter  = __cccc_validate_enter;
    v.leave  = __cccc_validate_leave;
    if (MemberHasAttr(g->member, "owned") || MemberHasAttr(g->member, "content"))
        __cccc_walk_target(&v, TypeBase(type), b, b, g->called, count, count);
    else
        __cccc_walk_value(&v, type, b, b, g->called);
    g->text   = v.text;
    g->length = v.length;
    g->room   = v.room;
    g->loops  = v.loops;
    g->extra  = v.extra;
    g->extras = v.extras;
}

// `in_union` when nothing says that the member is the one that is set.
[[cccc::comptime]]
void __cccc_setter(struct __cccc_derive *g, Member *m, bool in_union) {
    Type       *type  = MemberType(m), *whole = g->walked[0];
    const char *name  = MemberName(m);
    bool        owned = MemberHasAttr(m, "owned");
    if (__cccc_is_fixed(type) || (!owned && __cccc_owns(g, type)) ||
        (owned && (in_union || TypeIsAtomic(type))) ||
        __cccc_pointers_with(g, whole, name, true) ||
        (!owned && (MemberHasAttr(m, "bounds") || MemberHasAttr(m, "byte_count"))))
        return;
    const char *length = __cccc_accessor_length(g, m);
    Member     *n      = length ? __cccc_find(whole, length) : 0;
    if (length) {
        if (__cccc_pointers_with(g, whole, length, false) > 1)
            __CCCC_ERROR(g, "'%s' is the length of '%s' and another array; mark "
                            "one of them @skip(\"accessors\")",
                         g->mark, length, name);
        if (!n || TypeIsConst(MemberType(n)) || MemberIsBitfield(n))
            return;
    }
    if (owned && !MemberHasAttr(m, "free_with")) {
        if (!FindGlobal("free"))
            __CCCC_ERROR(g, "'%s' is freed, which needs #include <stdlib.h>",
                         g->mark, name);
        __cccc_check_target(g, TypeBase(type), name, length);
    }

    Type *inside[32];
    bool  pointer = owned || MemberHasAttr(m, "content");
    bool  checked = pointer ? MemberHasAttr(m, "range")
                            : __cccc_has_range(m, inside, 0);
    bool  answers = checked || (n && MemberHasAttr(n, "range"));

    __cccc_accessor_begin(g, "set", m, GetType(answers ? "_Bool" : "void"),
                          __cccc_unkept(MakePointer(whole)));
    Type *value = TypeKind(type) == TK_ARRAY
                      ? __cccc_unkept(
                            MakePointer(__cccc_const_of(TypeBase(type))))
                  : TypeKind(type) == TK_PTR ? MakePointer(TypeBase(type))
                                             : TypeUnqualified(type);
    FnAddParam(g->fn, "b", owned ? MakeMarked(value, "owned") : value);
    if (n)
        FnAddParam(g->fn, "c", TypeUnqualified(MemberType(n)));

    const char *count  = n ? "(long long)$3" : 0;
    const char *refuse = "return 0;";
    __cccc_put(g, "{");
    if (owned && answers) {
        // The value is this function's now, so it goes.
        struct __cccc_derive r = *g;
        r.text   = 0;
        r.length = r.room = 0;
        r.loops  = 100;
        __cccc_setter_release(&r, "$2", count);
        refuse = __cccc_format("if ($2 != $1->%s) { %s } return 0;", name, r.text);
    }
    if (n) {
        g->member = n;
        char *out = __cccc_out_of_range(g, MemberType(n), "$3", false, 0);
        g->member = m;
        if (out)
            __CCCC_PUT(g, "if (%s) { %s }", out, refuse);
    }
    if (checked)
        __cccc_setter_check(g, "$2", count, refuse);

    char *a = __cccc_format("$1->%s", name);
    if (owned) {
        char *had = n ? __cccc_format("(long long)$1->%s", length) : 0;
        __CCCC_PUT(g, "if (%s != $2) {", a);
        __cccc_setter_release(g, a, had);
        __cccc_put(g, "}");
        Type *base = TypeBase(type);
        if (n && !MemberHasAttr(m, "free_with") && __cccc_owns(g, base)) {
            int i = g->loops++;
            __CCCC_PUT(g, "else if (%s) for (long long i%d = %s; i%d < %s; i%d++)"
                          "  {",
                       a, i, count, i, had, i);
            if (TypeSame(base, whole))
                __CCCC_PUT(g, "%s_destroy((void *)&%s[i%d]);", g->type_name, a, i);
            else
                __cccc_release(g, base, __cccc_format("%s[i%d]", a, i), name);
            __cccc_put(g, "}");
        }
    }
    if (TypeKind(type) == TK_ARRAY)
        __CCCC_PUT(g, "__builtin_memmove((void *)%s, (const void *)$2,"
                      " sizeof %s);",
                   a, a);
    else
        __CCCC_PUT(g, "%s = $2;", a);
    if (n)
        __CCCC_PUT(g, "$1->%s = $3;", length);
    __cccc_put(g, answers ? "return 1; }" : "}");
    __cccc_accessor_end(g, "set");
}

[[cccc::comptime]]
void __cccc_accessors_of(struct __cccc_derive *g, Type *type, bool getters,
                         bool setters, bool in_union) {
    in_union |= TypeKind(type) == TK_UNION;
    for (int i = 0; i < StructMemberCount(type); i++) {
        Member *m = StructMemberAt(type, i);
        if (!MemberName(m)) {
            if (__cccc_is_record(MemberType(m)))
                __cccc_accessors_of(g, MemberType(m), getters, setters, in_union);
            continue;
        }
        if (__cccc_skips(m, g->skip))
            continue;
        if (TypeIsVector(MemberType(m)))
            __cccc_unsupported(g, MemberName(m), "is a vector");
        if (getters)
            __cccc_getter(g, m);
        if (setters)
            __cccc_setter(g, m, in_union);
    }
}

[[cccc::comptime]]
void __cccc_accessor_functions(AttrTarget *target, const char *mark, bool getters,
                               bool setters) {
    struct __cccc_derive g = {.mark = mark, .skip = "accessors", .unions = true};
    Type *type = __cccc_derive_target(&g, target);
    __cccc_enter_struct(&g, type, g.type_name);
    __cccc_accessors_of(&g, type, getters, setters, false);
}

[[cccc::comptime(attribute("getters"))]] void
__cccc_getters(AttrTarget *target) {
    __cccc_accessor_functions(target, "getters", true, false);
}

[[cccc::comptime(attribute("setters"))]] void
__cccc_setters(AttrTarget *target) {
    __cccc_accessor_functions(target, "setters", false, true);
}

[[cccc::comptime(attribute("accessors"))]] void
__cccc_accessors(AttrTarget *target) {
    __cccc_accessor_functions(target, "accessors", true, true);
}

#endif // __CCCC_DERIVE_ACCESSORS_H
