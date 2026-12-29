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
 * @file derive/lifecycle.h
 * @brief Copying and freeing a struct with what its `@owned` members lead to.
 *
 * | Mark | Defines, for a struct `T` |
 * |---|---|
 * | `@destroy` | `void T_destroy(T *a)`, `a.destroy()` |
 * | `@clone` | `int T_clone(const T *a, T *b)`, `a.clone(&b)`, 0 on success |
 * | `@lifecycle` | both |
 * | `@clone_skip` | on a member: zero in the copy |
 * | `@free_with(f)` | on an `@owned` member: `f(p)` frees it, instead of `free` |
 */

#ifndef __CCCC_DERIVE_LIFECYCLE_H
#define __CCCC_DERIVE_LIFECYCLE_H

#include <cccc/derive/common.h>
#ifdef __CCCC__
#pragma cccc comptime
#endif

#define __CCCC_ERROR(g, ...) MacroErrorAt((g)->site, "@%s: " __VA_ARGS__)

// The method of `type`. The struct the function is for may get it later.
[[cccc::comptime]]
Obj *__cccc_method_of(struct __cccc_derive *g, Type *type, const char *name) {
    return TypeSame(type, g->walked[0]) ? TypeMethodSoFar(type, name)
                                        : TypeMethod(type, name);
}

// Whether a value of `type` holds something to free.
[[cccc::comptime]]
bool __cccc_owns(struct __cccc_derive *g, Type *type) {
    if (TypeKind(type) == TK_ARRAY)
        return __cccc_owns(g, TypeBase(type));
    if (TypeKind(type) == TK_PTR)
        return ParamHasAttr(type, "owned");
    if (!__cccc_is_record(type))
        return false;
    if (__cccc_method_of(g, type, "destroy") ||
        (g->skip && __cccc_method_of(g, type, "clone")))
        return true;
    for (int i = 0; i < StructMemberCount(type); i++) {
        Member *m = StructMemberAt(type, i);
        if (MemberHasAttr(m, "owned") || __cccc_owns(g, MemberType(m)))
            return true;
    }
    return false;
}

// Whether `type` ends in an array without a length.
[[cccc::comptime]]
bool __cccc_is_open(Type *type) {
    if (TypeKind(type) == TK_ARRAY)
        return TypeArrayLen(type) <= 0;
    int count = __cccc_is_record(type) ? StructMemberCount(type) : 0;
    return count && __cccc_is_open(MemberType(StructMemberAt(type, count - 1)));
}

// Goes into struct `type`, unless it is already in it.
[[cccc::comptime]]
void __cccc_enter_struct(struct __cccc_derive *g, Type *type,
                         const char *name) {
    for (int i = 0; i < g->depth; i++)
        if (TypeSame(g->walked[i], type))
            __CCCC_ERROR(g, "'%s' contains itself through a pointer; mark it "
                            "@%s too",
                         g->mark, TypeName(type) ? TypeName(type) : name,
                         g->mark);
    if (g->depth == 32)
        __CCCC_ERROR(g, "structs are nested more than 32 deep at '%s'", g->mark,
                     name);
    g->walked[g->depth++] = type;
}

[[cccc::comptime]]
void __cccc_check_union(struct __cccc_derive *g, Type *type, const char *name) {
    if (TypeKind(type) == TK_UNION)
        __CCCC_ERROR(g, "'%s' is a union that owns something, and nothing says "
                        "which member is set; give its type the methods 'clone' "
                        "and 'destroy'",
                     g->mark, *name ? name : "(unnamed)");
}

// Whether `type` is the typedef `name`, which may be void.
[[cccc::comptime]]
bool __cccc_is_named(Type *type, const char *name) {
    Type *named = FindType(name);
    return named && TypeSame(type, named) &&
           (TypeKind(type) != TK_VOID ||
            (TypeName(type) && !strcmp(TypeName(type), name)));
}

// What an @owned pointer to `base` leads to can be freed, or copied.
[[cccc::comptime]]
void __cccc_check_target(struct __cccc_derive *g, Type *base, const char *name,
                         const char *count) {
    const char *type_name = TypeName(base);
    if (TypeKind(base) == TK_FUNC)
        __CCCC_ERROR(g, "'%s' points to a function", g->mark, name);
    bool        file      = __cccc_is_named(base, "FILE");
    if (file || __cccc_is_named(base, "DIR"))
        __CCCC_ERROR(g, "'%s' is a %s *, which 'free' does not close; mark it "
                        "@free_with(%s)",
                     g->mark, name, file ? "FILE" : "DIR",
                     file ? "fclose" : "closedir");
    if (__cccc_is_record(base) && TypeSize(base) < 0 && count)
        __CCCC_ERROR(g, "'%s' is an array of '%s', which has to be defined "
                        "before",
                     g->mark, name, type_name);
}

// The length of member `m` in the struct at `in`, or NULL.
[[cccc::comptime]]
char *__cccc_count_of(struct __cccc_derive *g, Member *m, const char *in,
                      const char *name) {
    if (TypeIsAtomic(MemberType(m)))
        __CCCC_ERROR(g, "'%s' is _Atomic, and another thread may be using it",
                     g->mark, name);
    const char *length = __cccc_length_name(g, m, name);
    return length ? __cccc_format("(long long)%s%s", in, length) : 0;
}

// The member that a pointer at `a` is, when it leads to the struct the function
// is for: a list to follow in a loop. Otherwise NULL.
[[cccc::comptime]]
const char *__cccc_list_member(struct __cccc_derive *g, Type *base,
                               const char *a, const char *count) {
    if (count || strncmp(a, "$1->", 4) || strchr(a, '[') ||
        !TypeSame(base, g->walked[0]))
        return 0;
    return a + 4;
}

// `a` without const.
[[cccc::comptime]]
char *__cccc_plain(const char *a) {
    return __cccc_format("(*(typeof_unqual(%s) *)&%s)", a, a);
}

[[cccc::comptime]]
void __cccc_zero(struct __cccc_derive *g, const char *a) {
    __CCCC_PUT(g, "__builtin_memset((void *)&%s, 0, sizeof(%s));", a, a);
}

[[cccc::comptime]]
void __cccc_release(struct __cccc_derive *g, Type *type, const char *a,
                    const char *name);

[[cccc::comptime]]
void __cccc_release_target(struct __cccc_derive *g, Type *base, const char *a,
                           const char *name, const char *count) {
    __cccc_check_target(g, base, name, count);
    __CCCC_PUT(g, "if (%s) {", a);
    const char *list = __cccc_list_member(g, base, a, count);
    if (list) {
        __CCCC_PUT(g, "__typeof__($1) p = (__typeof__($1))%s;", a);
        __cccc_zero(g, a);
        __CCCC_PUT(g, "while (p) { __typeof__($1) next = (__typeof__($1))p->%s;",
                   list);
        __cccc_zero(g, __cccc_format("p->%s", list));
        __cccc_put(g, "p->destroy(); free((void *)p); p = next; } }");
        return;
    }
    if (__cccc_is_record(base) && TypeSize(base) < 0 &&
        !__cccc_method_of(g, base, "destroy")) {
        // Its own function comes with its definition.
        char *callee = __cccc_format("%s_destroy", TypeCName(base));
        Obj  *own    = FnPrototype(callee, GetType("void"));
        if (!TypeParamCount(ObjType(own)))
            FnAddParam(own, "a", __cccc_unkept(MakePointer(base)));
        PublishNode(own);
        __CCCC_PUT(g, "%s((void *)%s);", callee, a);
    } else if (__cccc_owns(g, base) && count) {
        int index = g->loops++;
        __CCCC_PUT(g, "for (long long i%d = 0; i%d < %s; i%d++) {", index,
                   index, count, index);
        __cccc_release(g, base, __cccc_format("%s[i%d]", a, index),
                       __cccc_format("%s[]", name));
        __cccc_put(g, "}");
    } else if (__cccc_owns(g, base)) {
        __cccc_release(g, base, __cccc_format("(*%s)", a), name);
    }
    __CCCC_PUT(g, "free((void *)%s);", a);
    __cccc_zero(g, a);
    __cccc_put(g, "}");
}

// Frees what the members of the struct at `in`, as `$1->`, own.
[[cccc::comptime]]
void __cccc_release_members(struct __cccc_derive *g, Type *type, const char *in,
                            const char *name) {
    for (int i = 0; i < StructMemberCount(type); i++) {
        Member     *m     = StructMemberAt(type, i);
        const char *field = MemberName(m);
        if (!field) {
            if (!__cccc_owns(g, MemberType(m)))
                continue;
            __cccc_check_union(g, MemberType(m), name);
            __cccc_release_members(g, MemberType(m), in, name);
            continue;
        }
        const char *a      = __cccc_format("%s%s", in, field);
        const char *called = __cccc_format("%s%s", name, field);
        if (!MemberHasAttr(m, "owned")) {
            __cccc_release(g, MemberType(m), a, called);
        } else if (MemberHasAttr(m, "free_with")) {
            const char *function =
                ObjName(NodeVarObj(MemberAttrArg(m, "free_with", 0)));
            const char *pointer = TypeKind(TypeBase(MemberType(m))) == TK_VOID
                                      ? "void"
                                      : __cccc_format("typeof_unqual(*%s)", a);
            __CCCC_PUT(g, "if (%s) { %s((%s *)%s);", a, function, pointer, a);
            __cccc_zero(g, a);
            __cccc_put(g, "}");
        } else {
            __cccc_release_target(g, TypeBase(MemberType(m)), a, called,
                                  __cccc_count_of(g, m, in, called));
        }
    }
}

// Frees what the value `a` owns.
[[cccc::comptime]]
void __cccc_release(struct __cccc_derive *g, Type *type, const char *a,
                    const char *name) {
    if (!__cccc_owns(g, type))
        return;
    if (TypeKind(type) == TK_ARRAY) {
        int index = g->loops++;
        __CCCC_PUT(g, "for (long long i%d = 0; i%d < %d; i%d++) {", index,
                   index, TypeArrayLen(type), index);
        __cccc_release(g, TypeBase(type), __cccc_format("%s[i%d]", a, index),
                       __cccc_format("%s[]", name));
        __cccc_put(g, "}");
    } else if (TypeKind(type) == TK_PTR) {
        __cccc_release_target(g, TypeBase(type), a, name, 0);
    } else if (__cccc_method_of(g, type, "destroy")) {
        __CCCC_PUT(g, "%s.destroy();", __cccc_plain(a));
    } else {
        __cccc_check_union(g, type, name);
        __cccc_enter_struct(g, type, name);
        __cccc_release_members(g, type, __cccc_format("%s.", a),
                               __cccc_format("%s.", name));
        g->depth--;
    }
}

[[cccc::comptime]]
void __cccc_lifecycle_begin(struct __cccc_derive *g, AttrTarget *target,
                            Type *result, bool alone) {
    if (!FindGlobal("malloc"))
        MacroErrorAt(0, "@%s needs #include <stdlib.h>", g->mark);
    Type *type = AttrTargetType(target);
    __cccc_derive_begin(g, target, result, alone ? 0 : MakePointer(type), alone,
                        0);
    __cccc_enter_struct(g, type, g->type_name);
}

[[cccc::comptime(attribute("destroy"))]] void
__cccc_destroy(AttrTarget *target) {
    struct __cccc_derive g = {.mark = "destroy", .changes = true};
    __cccc_lifecycle_begin(&g, target, GetType("void"), true);
    __cccc_put(&g, "{");
    __cccc_release_members(&g, AttrTargetType(target), "$1->", "");
    __cccc_put(&g, "}");
    __cccc_derive_body(&g);
}

// Undoes the copy and reports that memory ran out.
[[cccc::comptime]]
void __cccc_clone_fail(struct __cccc_derive *g) {
    // A method of one's own can have any C name; a missing one is T_destroy.
    if (__cccc_method_of(g, g->walked[0], "destroy"))
        __cccc_put(g, "{ r.destroy(); return 1; }");
    else
        __CCCC_PUT(g, "{ %s_destroy(&r); return 1; }", g->type_name);
}

// Clears what a plain copy of the value `d` shares with the original.
[[cccc::comptime]]
void __cccc_unshare(struct __cccc_derive *g, Type *type, const char *d);

[[cccc::comptime]]
void __cccc_unshare_members(struct __cccc_derive *g, Type *type,
                            const char *in) {
    for (int i = 0; i < StructMemberCount(type); i++) {
        Member *m = StructMemberAt(type, i);
        char   *d = __cccc_format("%s%s", in, MemberName(m) ? MemberName(m) : "");
        if (!MemberName(m) && __cccc_is_record(MemberType(m)))
            __cccc_unshare_members(g, MemberType(m), in);
        else if (MemberHasAttr(m, "clone_skip") && MemberIsBitfield(m))
            __CCCC_PUT(g, "%s = 0;", d);
        else if (MemberHasAttr(m, "clone_skip") &&
                 __cccc_is_open(MemberType(m)))
            continue;
        else if (MemberHasAttr(m, "clone_skip") || MemberHasAttr(m, "owned"))
            __cccc_zero(g, d);
        else
            __cccc_unshare(g, MemberType(m), d);
    }
}

[[cccc::comptime]]
void __cccc_unshare(struct __cccc_derive *g, Type *type, const char *d) {
    if (__cccc_is_record(type) && !__cccc_method_of(g, type, "destroy") &&
        !__cccc_method_of(g, type, "clone")) {
        __cccc_unshare_members(g, type, __cccc_format("%s.", d));
    } else if (TypeKind(type) == TK_ARRAY && __cccc_owns(g, type)) {
        int index = g->loops++;
        __CCCC_PUT(g, "for (long long i%d = 0; i%d < %d; i%d++) {", index,
                   index, TypeArrayLen(type), index);
        __cccc_unshare(g, TypeBase(type), __cccc_format("%s[i%d]", d, index));
        __cccc_put(g, "}");
    } else if (__cccc_owns(g, type)) {
        __cccc_zero(g, d);
    }
}

// Gives `d`, a plain copy of the value `s`, its own copy of what `s` owns.
[[cccc::comptime]]
void __cccc_copy(struct __cccc_derive *g, Type *type, const char *d,
                 const char *s, const char *name);

[[cccc::comptime]]
void __cccc_copy_members(struct __cccc_derive *g, Type *type, const char *to,
                         const char *from, const char *name);

// A list whose nodes `s` and the ones after it are, linked by member `next`.
[[cccc::comptime]]
void __cccc_copy_list(struct __cccc_derive *g, Type *type, const char *s,
                      const char *next) {
    int id = g->loops++;
    __CCCC_PUT(g, "{ __typeof__(&r) last%d = &r;"
                  "  for (__typeof__($1) s%d = %s; s%d; s%d = s%d->%s) {"
                  "    __typeof__(&r) d%d = calloc(1, sizeof r); if (!d%d)",
               id, id, s, id, id, id, next, id, id);
    __cccc_clone_fail(g);
    __CCCC_PUT(g, "__builtin_memcpy((void *)d%d, (const void *)s%d, sizeof r);",
               id, id);
    char *to = __cccc_format("d%d->", id);
    __cccc_unshare_members(g, type, to);
    __CCCC_PUT(g, "__builtin_memcpy((void *)&last%d->%s, &d%d, sizeof d%d);"
                  "last%d = d%d;",
               id, next, id, id, id, id);
    // Each node starts over at the struct itself.
    int depth = g->depth;
    g->depth  = 1;
    g->list   = next;
    __cccc_copy_members(g, type, to, __cccc_format("s%d->", id), "");
    g->list  = 0;
    g->depth = depth;
    __cccc_put(g, "} }");
}

// `d` is NULL, and gets a copy of what the pointer `s` leads to.
[[cccc::comptime]]
void __cccc_copy_target(struct __cccc_derive *g, Type *base, const char *d,
                        const char *s, const char *name, const char *count) {
    __cccc_check_target(g, base, name, count);
    if (TypeKind(base) == TK_VOID)
        __CCCC_ERROR(g, "'%s' points to void, so its size is not known; mark it "
                        "@clone_skip",
                     g->mark, name);
    const char *list = __cccc_list_member(g, base, s, count);
    if (list) {
        __cccc_copy_list(g, base, s, list);
        return;
    }
    int  id  = g->loops++;
    bool own = __cccc_is_record(base) &&
               (__cccc_method_of(g, base, "clone") || __cccc_method_of(g, base, "destroy"));
    __CCCC_PUT(g, "if (%s) { void *p%d;", s, id);
    if (__cccc_is_record(base) && TypeSize(base) < 0) {
        if (own)
            __CCCC_ERROR(g, "'%s' leads to '%s', which has to be defined before",
                         g->mark, name, TypeName(base));
        // A function that knows its size comes with its definition.
        char *callee = __cccc_format("__cccc_%s_clone_new", TypeCName(base));
        Obj  *make   = FnPrototype(callee, MakePointer(GetType("void")));
        if (!TypeParamCount(ObjType(make)))
            FnAddParam(make, "a", __cccc_unkept(MakePointer(MakeConst(base))));
        PublishNode(make);
        __CCCC_PUT(g, "p%d = %s(%s); if (!p%d)", id, callee, s, id);
        __cccc_clone_fail(g);
        __CCCC_PUT(g, "__builtin_memcpy((void *)&%s, &p%d, sizeof p%d); }", d,
                   id, id);
        return;
    }
    if (__cccc_is_open(base) && !own)
        __CCCC_ERROR(g, "'%s' leads to a '%s', which ends in an array without a "
                        "length; mark it @clone_skip",
                     g->mark, name, TypeName(base));

    if (count)
        __CCCC_PUT(g, "long long n%d = %s > 0 ? %s : 0;", id, count, count);
    else if (__cccc_is_text(base))
        __CCCC_PUT(g, "long long n%d = 1; for (; %s[n%d - 1]; n%d++) ;", id, s,
                   id, id);
    else
        __CCCC_PUT(g, "long long n%d = 1;", id);
    __CCCC_PUT(g, "p%d = calloc(n%d ? n%d : 1, sizeof *%s); if (!p%d)", id, id,
               id, s, id);
    __cccc_clone_fail(g);
    // An element with its own clone stays zero until that has run.
    if (!own)
        __CCCC_PUT(g, "__builtin_memcpy(p%d, (const void *)%s,"
                      "                 n%d * sizeof *%s);",
                   id, s, id, s);
    char *element = __cccc_format("%s[i%d]", d, id);
    char *each    = __cccc_format("for (long long i%d = 0; i%d < n%d; i%d++) {",
                                  id, id, id, id);
    bool  deep    = __cccc_owns(g, base) || __cccc_is_record(base);
    if (deep && !own) {
        char *q = __cccc_format("q%d", id);
        __CCCC_PUT(g, "{ typeof_unqual(*%s) *%s = p%d;", s, q, id);
        __cccc_put(g, each);
        __cccc_unshare(g, base, __cccc_format("%s[i%d]", q, id));
        __cccc_put(g, "} }");
    }
    __CCCC_PUT(g, "__builtin_memcpy((void *)&%s, &p%d, sizeof p%d);", d, id, id);
    if (deep) {
        __cccc_put(g, each);
        __cccc_copy(g, base, element, __cccc_format("%s[i%d]", s, id),
                    count ? __cccc_format("%s[]", name) : name);
        __cccc_put(g, "}");
    }
    __cccc_put(g, "}");
}

[[cccc::comptime]]
void __cccc_copy_members(struct __cccc_derive *g, Type *type, const char *to,
                         const char *from, const char *name) {
    for (int i = 0; i < StructMemberCount(type); i++) {
        Member     *m     = StructMemberAt(type, i);
        const char *field = MemberName(m);
        if (!field) {
            if (!__cccc_owns(g, MemberType(m)))
                continue;
            __cccc_check_union(g, MemberType(m), name);
            __cccc_copy_members(g, MemberType(m), to, from, name);
            continue;
        }
        const char *called = __cccc_format("%s%s", name, field);
        const char *d      = __cccc_format("%s%s", to, field);
        const char *s      = __cccc_format("%s%s", from, field);
        if (MemberHasAttr(m, "clone_skip"))
            continue;
        if (__cccc_is_open(MemberType(m)) &&
            TypeKind(MemberType(m)) == TK_ARRAY)
            __CCCC_ERROR(g, "'%s' is an array without a length, which is not "
                            "copied; mark it @clone_skip",
                         g->mark, called);
        if (!MemberHasAttr(m, "owned")) {
            __cccc_copy(g, MemberType(m), d, s, called);
            continue;
        }
        if (MemberHasAttr(m, "free_with"))
            __CCCC_ERROR(g, "'%s' is @free_with(%s), and nothing says how to "
                            "copy it; mark it @clone_skip",
                         g->mark, called,
                         ObjName(NodeVarObj(MemberAttrArg(m, "free_with", 0))));
        const char *length = __cccc_length_name(g, m, called);
        Member     *counts = length ? StructMemberFind(type, length) : 0;
        if (counts && MemberHasAttr(counts, "clone_skip"))
            __CCCC_ERROR(g, "'%s' is @clone_skip, but '%s' needs it as its "
                            "length",
                         g->mark, length, called);
        char *count = __cccc_count_of(g, m, from, called);
        if (g->list && strchr(s, '>') && !strcmp(strchr(s, '>') + 1, g->list))
            continue;
        __cccc_copy_target(g, TypeBase(MemberType(m)), d, s, called, count);
    }
}

[[cccc::comptime]]
void __cccc_copy(struct __cccc_derive *g, Type *type, const char *d,
                 const char *s, const char *name) {
    int kind = TypeKind(type);
    if (__cccc_is_record(type)) {
        Obj *clone   = __cccc_method_of(g, type, "clone");
        Obj *destroy = __cccc_method_of(g, type, "destroy");
        // The function this is for finds its @destroy later.
        if (!clone != !destroy && !TypeSame(type, g->walked[0]))
            __CCCC_ERROR(g, "'%s' is a '%s', which has its own method '%s' but "
                            "no '%s' to match it",
                         g->mark, name, TypeName(type),
                         clone ? "clone" : "destroy",
                         clone ? "destroy" : "clone");
        if (clone) {
            if (TypeParamCount(ObjType(clone)) != 2 ||
                !TypeSame(TypeParamAt(ObjType(clone), 1), MakePointer(type)) ||
                TypeKind(TypeReturnType(ObjType(clone))) == TK_VOID)
                __CCCC_ERROR(g, "'%s' is a '%s', whose own 'clone' has to be "
                                "int %s(const %s *, %s *)",
                             g->mark, name, TypeName(type), ObjName(clone),
                             TypeName(type), TypeName(type));
            __CCCC_PUT(g, "if (%s.clone(&%s))", s, __cccc_plain(d));
            __cccc_clone_fail(g);
            return;
        }
        if (TypeKind(type) == TK_UNION) {
            if (__cccc_owns(g, type))
                __cccc_check_union(g, type, name);
            return;
        }
        __cccc_enter_struct(g, type, name);
        __cccc_copy_members(g, type, __cccc_format("%s.", d),
                            __cccc_format("%s.", s), __cccc_format("%s.", name));
        g->depth--;
    } else if (kind == TK_ARRAY && (__cccc_owns(g, type) ||
                                    __cccc_is_record(TypeBase(type)))) {
        int index = g->loops++;
        __CCCC_PUT(g, "for (long long i%d = 0; i%d < %d; i%d++) {", index,
                   index, TypeArrayLen(type), index);
        __cccc_copy(g, TypeBase(type), __cccc_format("%s[i%d]", d, index),
                    __cccc_format("%s[i%d]", s, index),
                    __cccc_format("%s[]", name));
        __cccc_put(g, "}");
    } else if (kind == TK_PTR && ParamHasAttr(type, "owned")) {
        __cccc_copy_target(g, TypeBase(type), d, s, name, 0);
    }
}

// Declares `T_destroy`, which a mark below may define.
[[cccc::comptime]]
void __cccc_publish_destroy(struct __cccc_derive *g, Type *type) {
    Obj *destroy =
        FnPrototype(__cccc_format("%s_destroy", g->type_name), GetType("void"));
    if (!TypeParamCount(ObjType(destroy)))
        FnAddParam(destroy, "a", __cccc_unkept(MakePointer(type)));
    PublishNode(destroy);
}

[[cccc::comptime(attribute("clone"))]] void
__cccc_clone(AttrTarget *target) {
    struct __cccc_derive g    = {.mark = "clone", .skip = "clone_skip"};
    Type                *type = AttrTargetType(target);
    __cccc_lifecycle_begin(&g, target, GetType("int"), false);
    if (!__cccc_method_of(&g, type, "destroy"))
        __cccc_publish_destroy(&g, type);
    __cccc_put(&g, "{ __typeof__(*$2) r;"
                   "  __builtin_memcpy((void *)&r, (const void *)$1, sizeof r);");
    __cccc_unshare_members(&g, type, "r.");
    __cccc_copy_members(&g, type, "r.", "$1->", "");
    __cccc_put(&g, "__builtin_memcpy((void *)$2, (const void *)&r, sizeof r);"
                   "return 0; }");
    __cccc_derive_body(&g);

    // For a struct that owns one of these before its definition.
    char *name = __cccc_format("__cccc_%s_clone_new", g.type_name);
    Obj  *make = MakeFunction(name, MakePointer(GetType("void")));
    FnAddParam(make, "a", __cccc_unkept(MakePointer(MakeConst(type))));
    AddAttribute(make, "gnu::weak");
    PublishNode(make);
    WithFn(make) {
        FnSetBody(make, Quote("{ void *p = calloc(1, sizeof *$1);"
                              "  if (p && $1->clone(p)) { free(p); p = 0; }"
                              "  return p; }",
                              MakeParamRef(make, "a")));
    }
}

[[cccc::comptime(attribute("lifecycle"))]] void
__cccc_lifecycle(AttrTarget *target) {
    __cccc_destroy(target);
    __cccc_clone(target);
}

[[cccc::comptime(attribute("clone_skip"))]] void
__cccc_clone_skip(AttrTarget *target) {
    __cccc_skip_mark(target, "clone_skip");
}

[[cccc::comptime(attribute("free_with"))]] void
__cccc_free_with(AttrTarget *target, Node *function) {
    __cccc_skip_mark(target, "free_with");
    Member     *m    = AttrTargetMember(target);
    const char *name = AttrTargetName(target);
    Obj        *fn   = NodeVarObj(function);
    if (!MemberHasAttr(m, "owned"))
        MacroErrorAt(function, "'%s': @free_with needs @owned", name);
    if (MemberAttrArgCount(m, "owned") > 0 || MemberHasAttr(m, "count") ||
        ParamHasAttr(TypeBase(MemberType(m)), "owned"))
        MacroErrorAt(function,
                     "'%s': @free_with frees all that the member leads to, so it "
                     "goes without a length and without @owned inside the type",
                     name);
    if (!fn || TypeKind(ObjType(fn)) != TK_FUNC ||
        TypeParamCount(ObjType(fn)) != 1 ||
        TypeKind(TypeParamAt(ObjType(fn), 0)) != TK_PTR)
        MacroErrorAt(function,
                     "'%s': @free_with needs the name of a function that takes "
                     "one pointer",
                     name);
}

#endif // __CCCC_DERIVE_LIFECYCLE_H
