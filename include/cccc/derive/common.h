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
 * @file derive/common.h
 * @brief What the headers of <cccc/derive.h> share: walking the members of a
 * struct and writing the body of a function as text.
 *
 * | Mark | Meaning |
 * |---|---|
 * | `@skip("equals")` | `@equals`, `@hash` and `@compare` leave the member out |
 * | `@skip("dump")` | so do `@dump`, `@to_string` and `@from_string` |
 * | `@skip("json")` | so do `@to_json` and `@from_json` |
 * | `@skip("serialize")` | so do `@serialize` and `@deserialize` |
 * | `@skip("clone")` | the member is zero in the copy |
 * | `@skip("accessors")` | the member has no getter and no setter |
 * | `@skip("validate")` | `@validate` and `@clamp` leave the member out |
 * | `@skip` | all of these; `@skip("json", "dump")` names several |
 */

#ifndef __CCCC_DERIVE_COMMON_H
#define __CCCC_DERIVE_COMMON_H

#include <cccc/operators.h>
#include <cccc/ownership.h>
#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <cccc/reflection.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// A function being generated. In its body $1 and $2 are the parameters. `a` and
// `b` below are the same member as text, `$1->v[i0]` and `$2->v[i0]`; `name` is
// what messages call it, `v[]`.
struct __cccc_derive {
    const char *mark; // "equals"
    const char *skip; // what @skip calls it, "equals"
    const char *type_name;
    Obj        *fn;
    Node       *site; // where errors point: the struct
    char       *text;
    size_t      length, room;
    int         loops;
    Type       *walked[32]; // the structs around the member
    int         depth;
    bool        changes; // the first parameter is not const
    const char *list;    // @clone: the member a loop follows already
    Type       *third;   // of a third parameter, or NULL
    Node      **extra;   // $4 and on in the body
    int         extras;
    const char *pair;    // the function a type has along with its own `mark`
    bool        json;
    Member     *member; // the one being handled
    const char *called; // and what messages call it
    const char *refuse; // what @setters does with a value out of range
    bool        unions; // the mark is for unions too

    void (*scalar)(struct __cccc_derive *g, Type *type, const char *a,
                   const char *b, const char *name);
    // `count` chars; without `all`, up to a zero before that. NULL is no limit.
    void (*string)(struct __cccc_derive *g, const char *a, const char *b,
                   const char *count, bool all);
    // Calls the function that struct `type` has of its own, if it has one.
    bool (*own)(struct __cccc_derive *g, Type *type, const char *a,
                const char *b, const char *name);
    // Around what a pointer leads to, with the lengths of an array or NULL.
    void (*enter)(struct __cccc_derive *g, const char *a, const char *b,
                  const char *na, const char *nb);
    void (*leave)(struct __cccc_derive *g, const char *na, const char *nb);
    // Optional: before the first member or element, before each, after the last.
    // A list has no `type_name` and no `member`.
    void (*open)(struct __cccc_derive *g, const char *type_name);
    void (*item)(struct __cccc_derive *g, Member *member, bool first);
    void (*close)(struct __cccc_derive *g, bool list);
    // Optional: whether the function has anything to do for a member.
    bool (*wants)(struct __cccc_derive *g, Member *member);
    // Optional: the members to handle, before anything is written.
    void (*check)(struct __cccc_derive *g, Member **members, int count);
    // Optional: the order of `count` members, and which are swapped.
    void (*sort)(Member **members, int count);
    bool (*reversed)(Member *member);
};

[[cccc::comptime]]
char *__cccc_format(const char *format, ...) {
    va_list args;
    va_start(args, format);
    int size = vsnprintf(0, 0, format, args);
    va_end(args);
    char *text = malloc(size + 1);
    va_start(args, format);
    vsnprintf(text, size + 1, format, args);
    va_end(args);
    return text;
}

// Adds to the body.
[[cccc::comptime]]
void __cccc_put(struct __cccc_derive *g, const char *text) {
    size_t size = strlen(text);
    if (g->length + size + 1 > g->room) {
        g->room = (g->length + size + 1) * 2;
        g->text = realloc(g->text, g->room);
    }
    memcpy(g->text + g->length, text, size + 1);
    g->length += size;
}

#define __CCCC_PUT(g, ...) __cccc_put(g, __cccc_format(__VA_ARGS__))

// A cast to the type of `to`, for a value whose range is checked after it.
[[cccc::comptime]]
char *__cccc_cast_like(const char *to, bool bits) {
    return __cccc_format("(__typeof__(%s%s))", to, bits ? " + 0" : "");
}

// Part 0 or 1 of the complex number `a`, as a double or long double.
[[cccc::comptime]]
char *__cccc_complex_part(Type *type, const char *a, int part) {
    int size = TypeSize(type) / 2;
    return __cccc_format("(%s)((const %s *)&%s)[%d]",
                         size > 8 ? "long double" : "double",
                         size > 8    ? "long double"
                         : size == 8 ? "double"
                                     : "float",
                         a, part);
}

// `value` as a literal of 64 bits, unsigned if `without` a sign.
[[cccc::comptime]]
char *__cccc_whole(long long value, bool without) {
    if (without)
        return __cccc_format("%lluull", (unsigned long long)value);
    // The smallest one has no literal of its own.
    return value < -9223372036854775807ll
               ? __cccc_format("(-9223372036854775807ll - 1)")
               : __cccc_format("%lldll", value);
}

// The value of constant `i` of enum `type`.
[[cccc::comptime]]
char *__cccc_enum_value(Type *type, int i) {
    return __cccc_whole(EnumValue(type, i), TypeIsUnsigned(type));
}

// Whether the enum `type` is marked @bitflags. `mark` marks it.
[[cccc::comptime]]
bool __cccc_flag_enum(Type *type, bool mark) {
    static Type **marked;
    static int    count;
    type = TypeUnqualified(type);
    for (int i = 0; i < count; i++)
        if (TypeSame(type, marked[i]))
            return true;
    if (mark) {
        marked = realloc(marked, (size_t)(count + 1) * sizeof *marked);
        marked[count++] = type;
    }
    return false;
}

[[cccc::comptime]]
bool __cccc_is_real(Type *type) {
    int kind = TypeKind(type);
    return kind == TK_FLOAT || kind == TK_DOUBLE || kind == TK_LDOUBLE ||
           kind == TK_FLOAT16;
}

[[cccc::comptime]]
bool __cccc_is_text(Type *type) {
    return TypeKind(type) == TK_CHAR && TypeSame(type, GetType("char"));
}

[[cccc::comptime]]
bool __cccc_is_record(Type *type) {
    return TypeKind(type) == TK_STRUCT || TypeKind(type) == TK_UNION;
}

[[cccc::comptime]]
void __cccc_walk_struct(struct __cccc_derive *g, Type *type, const char *a,
                        const char *b, const char *name);

[[cccc::comptime]]
void __cccc_walk_value(struct __cccc_derive *g, Type *type, const char *a,
                       const char *b, const char *name);

[[cccc::comptime]]
void __cccc_walk_target(struct __cccc_derive *g, Type *base, const char *a,
                        const char *b, const char *name, const char *na,
                        const char *nb);

// Whether `type` is marked itself, as the elements of `char *@owned *names`.
[[cccc::comptime]]
bool __cccc_is_followed(Type *type) {
    return TypeKind(type) == TK_PTR &&
           (ParamHasAttr(type, "owned") || ParamHasAttr(type, "content"));
}

// Whether `m` is left out of `what`: @skip("what"), or @skip for everything.
[[cccc::comptime]]
bool __cccc_skips(Member *m, const char *what) {
    for (int i = 0; i < MemberAttrCount(m); i++) {
        if (strcmp(MemberAttrNameAt(m, i), "skip"))
            continue;
        int count = MemberAttrArgCountAt(m, i);
        for (int k = 0; k < count; k++) {
            const char *name = StringLiteralValue(MemberAttrArgAt(m, i, k));
            if (name && !strcmp(name, what))
                return true;
        }
        if (!count)
            return true;
    }
    return false;
}

[[cccc::comptime]]
void __cccc_unsupported(struct __cccc_derive *g, const char *name,
                        const char *what) {
    MacroErrorAt(g->site, "@%s: '%s' %s; mark it @skip(\"%s\")", g->mark, name, what,
                 g->skip);
}

// The elements of an array, `count` of them.
[[cccc::comptime]]
void __cccc_walk_list(struct __cccc_derive *g, Type *element, const char *a,
                      const char *b, const char *name, const char *count) {
    int index = g->loops++;
    if (g->open)
        g->open(g, 0);
    __CCCC_PUT(g, "for (long long i%d = 0; i%d < %s; i%d++) {", index, index,
               count, index);
    if (g->item) {
        __CCCC_PUT(g, "if (i%d) {", index);
        g->item(g, 0, false);
        __cccc_put(g, "}");
    }
    __cccc_walk_value(g, element, __cccc_format("%s[i%d]", a, index),
                      __cccc_format("%s[i%d]", b, index),
                      __cccc_format("%s[]", name));
    __cccc_put(g, "}");
    if (g->close)
        g->close(g, true);
}

[[cccc::comptime]]
void __cccc_walk_value(struct __cccc_derive *g, Type *type, const char *a,
                       const char *b, const char *name) {
    int kind = TypeKind(type);
    if (TypeIsAtomic(type))
        __cccc_unsupported(g, name, "is _Atomic");
    if (TypeIsVector(type))
        __cccc_unsupported(g, name, "is a vector");
    if (__cccc_is_record(type)) {
        if (g->own(g, type, a, b, name))
            return;
        if (kind == TK_UNION)
            __cccc_unsupported(g, name, "is a union");
        __cccc_walk_struct(g, type, __cccc_format("%s.", a),
                           __cccc_format("%s.", b), __cccc_format("%s.", name));
    } else if (kind == TK_ARRAY) {
        int length = TypeArrayLen(type);
        if (length <= 0)
            __cccc_unsupported(g, name, "is an array without a length");
        char *count = __cccc_format("%d", length);
        if (__cccc_is_text(TypeBase(type)))
            g->string(g, a, b, count, false);
        else
            __cccc_walk_list(g, TypeBase(type), a, b, name, count);
    } else if (__cccc_is_followed(type)) {
        __cccc_walk_target(g, TypeBase(type), a, b, name, 0, 0);
    } else if ((kind >= TK_BOOL && kind <= TK_PTR) || kind == TK_BLOCK ||
               kind == TK_COMPLEX || kind == TK_BITINT || kind == TK_FLOAT16) {
        g->scalar(g, type, a, b, name);
    } else {
        __cccc_unsupported(g, name, "has a type it does not support");
    }
}

// `pointer` as a parameter that is not kept, for the borrow checker.
[[cccc::comptime]]
Type *__cccc_unkept(Type *pointer) {
    return MakeMarked(pointer, "noescape");
}

// The name of the member that holds the length of what `m` points to, or NULL.
[[cccc::comptime]]
const char *__cccc_length_name(struct __cccc_derive *g, Member *m,
                               const char *name) {
    const char *mark   = MemberHasAttr(m, "owned") ? "owned" : "content";
    const char *length = MemberAttrArgCount(m, mark)
                             ? NodeSiblingName(MemberAttrArg(m, mark, 0))
                             : 0;
    if (MemberHasAttr(m, "count")) {
        const char *count = NodeSiblingName(MemberAttrArg(m, "count", 0));
        if (!count)
            MacroErrorAt(g->site,
                         "@%s: the @count of '%s' has to be the name of a "
                         "member",
                         g->mark, name);
        if (length && strcmp(length, count))
            MacroErrorAt(g->site,
                         "@%s: '%s' has two lengths, @%s(%s) and @count(%s)",
                         g->mark, name, mark, length, count);
        return count;
    }
    if (!length &&
        (MemberHasAttr(m, "array") || MemberHasAttr(m, "byte_count") ||
         MemberHasAttr(m, "bounds") ||
         (MemberHasAttr(m, "ntarray") &&
          !__cccc_is_text(TypeBase(MemberType(m))))))
        MacroErrorAt(g->site,
                     "@%s: '%s' is an array and needs a length, @%s(n)",
                     g->mark, name, mark);
    return length;
}

// What the pointer `a` leads to: `na` elements, or a string or one element when
// that is NULL.
[[cccc::comptime]]
void __cccc_walk_target(struct __cccc_derive *g, Type *base, const char *a,
                        const char *b, const char *name, const char *na,
                        const char *nb) {
    int kind = TypeKind(base);
    if (kind == TK_VOID || kind == TK_FUNC)
        MacroErrorAt(g->site,
                     "@%s: '%s' points to %s, which has no value; mark it "
                     "@skip(\"%s\")",
                     g->mark, name, kind == TK_VOID ? "void" : "a function",
                     g->skip);

    bool incomplete = __cccc_is_record(base) && TypeSize(base) < 0;
    if (incomplete && na)
        MacroErrorAt(g->site,
                     "@%s: '%s' is an array of '%s', which has to be defined "
                     "before",
                     g->mark, name, TypeName(base));

    g->enter(g, a, b, na, nb);
    // Only @compare goes on with different lengths.
    const char *count =
        g->sort && na ? __cccc_format("(%s < %s ? %s : %s)", na, nb, na, nb)
                          : na;
    if (na && __cccc_is_text(base)) {
        g->string(g, a, b, count, true);
    } else if (na) {
        __cccc_walk_list(g, base, a, b, name, count);
    } else if (__cccc_is_text(base)) {
        g->string(g, a, b, 0, false);
    } else if (incomplete) {
        // Its own function comes with its definition.
        char *callee = __cccc_format("%s_%s", TypeCName(base), g->mark);
        Obj  *own    = FnPrototype(callee, TypeReturnType(ObjType(g->fn)));
        Type *self   = __cccc_unkept(
            MakePointer(g->changes ? base : MakeConst(base)));
        if (!TypeParamCount(ObjType(own))) {
            Type *mine = ObjType(g->fn);
            FnAddParam(own, "a", self);
            for (int i = 1; i < TypeParamCount(mine); i++)
                FnAddParam(own, i == 1 ? "b" : "c",
                           TypeSame(TypeParamAt(mine, 0), TypeParamAt(mine, i))
                               ? self
                               : TypeParamAt(mine, i));
        }
        PublishNode(own);
        g->own(g, base, a, b, callee);
    } else {
        __cccc_walk_value(g, base, __cccc_format("(*%s)", a),
                          __cccc_format("(*%s)", b), name);
    }
    g->leave(g, na, nb);
}

// What `m`, marked @owned or @content, points to. `in_a` and `in_b` lead to the
// struct it is in.
[[cccc::comptime]]
void __cccc_walk_pointer(struct __cccc_derive *g, Member *m, const char *in_a,
                         const char *in_b, const char *name) {
    if (TypeIsAtomic(MemberType(m)))
        __cccc_unsupported(g, name, "is _Atomic");
    const char *length = __cccc_length_name(g, m, name);
    char       *na     = 0, *nb = 0;
    if (length) {
        na = __cccc_format("(long long)%s%s", in_a, length);
        nb = __cccc_format("(long long)%s%s", in_b, length);
    }
    __cccc_walk_target(g, TypeBase(MemberType(m)),
                       __cccc_format("%s%s", in_a, MemberName(m)),
                       __cccc_format("%s%s", in_b, MemberName(m)), name, na, nb);
}

// Member `name` of `type`, or of an anonymous struct in it.
[[cccc::comptime]]
Member *__cccc_find(Type *type, const char *name) {
    for (int i = 0; i < StructMemberCount(type); i++) {
        Member *m = StructMemberAt(type, i);
        if (!MemberName(m) && __cccc_is_record(MemberType(m)))
            m = __cccc_find(MemberType(m), name);
        if (m && MemberName(m) && !strcmp(MemberName(m), name))
            return m;
    }
    return 0;
}

[[cccc::comptime]]
bool __cccc_left_out(struct __cccc_derive *g, Member *m) {
    return __cccc_skips(m, g->skip) || (g->wants && !g->wants(g, m));
}

// Whether every member of the anonymous struct or union `type` is left out.
[[cccc::comptime]]
bool __cccc_all_skipped(struct __cccc_derive *g, Type *type) {
    for (int i = 0; i < StructMemberCount(type); i++) {
        Member *m = StructMemberAt(type, i);
        if (MemberName(m) ? !__cccc_left_out(g, m)
                          : !MemberIsBitfield(m) &&
                                !__cccc_all_skipped(g, MemberType(m)))
            return false;
    }
    return true;
}

// Adds the members to handle to `members`, those of anonymous structs included.
[[cccc::comptime]]
int __cccc_collect(struct __cccc_derive *g, Type *type, Member **members,
                   int count, const char *name) {
    for (int i = 0; i < StructMemberCount(type); i++) {
        Member *m = StructMemberAt(type, i);
        if (!MemberName(m)) {
            if (MemberIsBitfield(m) || __cccc_all_skipped(g, MemberType(m)))
                continue;
            if (TypeKind(MemberType(m)) == TK_UNION)
                MacroErrorAt(g->site,
                             "@%s: '%s' has an anonymous union; mark its "
                             "members @skip(\"%s\")",
                             g->mark, name, g->skip);
            count = __cccc_collect(g, MemberType(m), members, count, name);
        } else if (!__cccc_left_out(g, m)) {
            if (count == 512)
                MacroErrorAt(g->site, "@%s: '%s' has more than 512 members",
                             g->mark, name);
            members[count++] = m;
        }
    }
    return count;
}

// `a`, `b` and `name` end in what a member's name follows, as `$1->`.
[[cccc::comptime]]
void __cccc_walk_struct(struct __cccc_derive *g, Type *type, const char *a,
                        const char *b, const char *name) {
    const char *type_name = g->depth ? TypeName(type) : g->type_name;
    const char *shown     = type_name ? type_name : name;
    for (int i = 0; i < g->depth; i++)
        if (TypeSame(g->walked[i], type))
            MacroErrorAt(g->site,
                         "@%s: '%s' contains itself through a pointer; mark it "
                         "@%s too",
                         g->mark, shown, g->mark);
    if (g->depth == 32)
        MacroErrorAt(g->site, "@%s: structs are nested more than 32 deep at '%s'",
                     g->mark, shown);
    g->walked[g->depth++] = type;

    Member **members = malloc(512 * sizeof *members);
    int      count   = __cccc_collect(g, type, members, 0, shown);
    if (g->check)
        g->check(g, members, count);
    if (g->sort)
        g->sort(members, count);
    if (g->open)
        g->open(g, type_name ? type_name : "");
    for (int i = 0; i < count; i++) {
        Member     *m      = members[i];
        const char *field  = MemberName(m);
        const char *called = __cccc_format("%s%s", name, field);
        const char *first = a, *second = b;
        g->member = m;
        g->called = called;
        if (g->reversed && g->reversed(m)) {
            first  = b;
            second = a;
        }
        if (g->item)
            g->item(g, m, i == 0);
        if (MemberHasAttr(m, "owned") || MemberHasAttr(m, "content"))
            __cccc_walk_pointer(g, m, first, second, called);
        else
            __cccc_walk_value(g, MemberType(m),
                              __cccc_format("%s%s", first, field),
                              __cccc_format("%s%s", second, field), called);
    }
    if (g->close)
        g->close(g, false);
    g->depth--;
}

// Whether struct `type` has the function to call; one with only its counterpart
// is an error.
[[cccc::comptime]]
bool __cccc_has_own(struct __cccc_derive *g, Type *type, Obj *own, Obj *pair,
                    const char *name) {
    if (!own && pair && !TypeSame(type, g->walked[0]))
        MacroErrorAt(g->site,
                     "@%s: '%s' is a '%s', which has its own '%s' but no '%s' to "
                     "match it",
                     g->mark, name, TypeName(type), g->pair, g->mark);
    return own != 0;
}

// The struct a mark is on.
[[cccc::comptime]]
Type *__cccc_derive_target(struct __cccc_derive *g, AttrTarget *target) {
    g->site    = MakeIntLiteral(0);
    SetToken(g->site, AttrTargetToken(target));
    Type *type = AttrTargetType(target);
    if ((AttrTargetKind(target) != ATTR_TARGET_TYPE &&
         AttrTargetKind(target) != ATTR_TARGET_TYPEDEF) ||
        !type || (TypeKind(type) != TK_STRUCT &&
                  !(g->unions && TypeKind(type) == TK_UNION)))
        MacroErrorAt(g->site, "@%s needs a struct%s", g->mark,
                     g->unions ? " or a union" : "");
    if (!AttrTargetName(target))
        MacroErrorAt(g->site, "@%s needs a struct with a name", g->mark);
    if (TypeSize(type) < 0)
        MacroErrorAt(g->site,
                     "@%s: '%s' has no members here; mark its definition",
                     g->mark, AttrTargetName(target));
    g->type_name = AttrTargetName(target);
    return type;
}

// Starts `T_<mark>(const T *a, ...)`, with a second parameter of type `other`,
// or `const T *` when that is NULL, unless `alone`.
[[cccc::comptime]]
void __cccc_derive_begin(struct __cccc_derive *g, AttrTarget *target,
                         Type *result, Type *other, bool alone,
                         const char *operator_symbol) {
    Type *type = __cccc_derive_target(g, target);
    Type *self   = __cccc_unkept(MakePointer(g->changes ? type : MakeConst(type)));
    g->fn = MakeFunction(__cccc_format("%s_%s", g->type_name, g->mark), result);
    FnAddParam(g->fn, "a", self);
    if (!alone)
        FnAddParam(g->fn, "b", other ? __cccc_unkept(other) : self);
    if (g->third)
        FnAddParam(g->fn, "c", g->third);
    AddAttribute(g->fn, "gnu::weak");
    // Published and bound before the body, which may call it.
    PublishNode(g->fn);
    if (operator_symbol)
        AddAttribute(g->fn, __cccc_format("cccc::operator(\"%s\")",
                                          operator_symbol));
    RegisterMethod(g->fn, type, g->mark);
}

// Makes the text the body of the function.
[[cccc::comptime]]
void __cccc_derive_body(struct __cccc_derive *g) {
    int    count = TypeParamCount(ObjType(g->fn));
    Node **nodes = malloc((3 + g->extras) * sizeof *nodes);
    WithFn(g->fn) {
        for (int i = 0; i < 3; i++)
            nodes[i] = i < count ? MakeParamRef(g->fn, i == 0   ? "a"
                                                       : i == 1 ? "b"
                                                                : "c")
                                 : 0;
        for (int i = 0; i < g->extras; i++)
            nodes[3 + i] = g->extra[i];
        FnSetBody(g->fn, QuoteN(g->text, nodes, g->extras ? 3 + g->extras : count));
    }
}

// Ends the function with `last`, after what each member needs.
[[cccc::comptime]]
void __cccc_derive_end(struct __cccc_derive *g, AttrTarget *target,
                       const char *first, const char *last) {
    __CCCC_PUT(g, "{%s", first);
    __cccc_walk_struct(g, AttrTargetType(target), "$1->",
                       TypeParamCount(ObjType(g->fn)) > 1 ? "$2->" : "", "");
    __CCCC_PUT(g, "%s}", last);
    __cccc_derive_body(g);
}

[[cccc::comptime]]
void __cccc_skip_mark(AttrTarget *target, const char *mark) {
    if (AttrTargetKind(target) != ATTR_TARGET_MEMBER)
        MacroErrorAt(0, "@%s is for members", mark);
}

[[cccc::comptime(attribute("skip"))]] void
__cccc_skip(AttrTarget *target, ...) {
    static const char *const known[] = {"equals", "dump", "clone", "json",
                                        "serialize", "validate", "accessors"};
    __cccc_skip_mark(target, "skip");
    Member *m    = AttrTargetMember(target);
    int     last = MemberAttrCount(m) - 1;
    while (strcmp(MemberAttrNameAt(m, last), "skip"))
        last--;
    for (int i = 0; i < MemberAttrArgCountAt(m, last); i++) {
        Node       *arg   = MemberAttrArgAt(m, last, i);
        const char *what  = StringLiteralValue(arg);
        bool        found = false;
        for (int k = 0; what && k < (int)(sizeof known / sizeof *known); k++)
            found |= !strcmp(what, known[k]);
        if (!found)
            MacroErrorAt(arg, "@skip takes \"equals\", \"dump\", \"clone\", "
                              "\"json\", \"serialize\", \"validate\" or "
                              "\"accessors\", or nothing to leave the member out "
                              "of all of them");
    }
}

#endif // __CCCC_DERIVE_COMMON_H
