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
 * @file derive/binary.h
 * @brief A struct as bytes that every platform reads alike, and back.
 *
 * | Mark | Defines, for a struct `T` |
 * |---|---|
 * | `@serialize` | `size_t T_serialize(const T *a, void *b, size_t c)`, `a.serialize(b, c)`: the size all of it needs |
 * | `@deserialize` | `long T_deserialize(const void *a, size_t b, T *c)`, `T.deserialize(a, b, &c)`: 0, the position of a mistake counted from 1, or -1 without memory |
 * | `@binary` | both |
 * | `@skip("serialize")` | on a member: left out |
 *
 * In comptime code, `Serialize` and `Deserialize` do the same for a value of any type.
 */

#ifndef __CCCC_DERIVE_BINARY_H
#define __CCCC_DERIVE_BINARY_H

#include <cccc/derive/fill.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#ifdef __CCCC__
#pragma cccc comptime
#endif

#pragma cccc emit begin
// `size` bytes at `at`. `length` counts all that was written.
typedef struct __cccc_bytes_out {
    unsigned char *at;
    size_t         size, length;
} __cccc_bytes_out;

// Every function that reads returns 0 on success, and otherwise leaves `at` where
// the mistake is.
typedef struct __cccc_bytes_in {
    const unsigned char *at, *end;
    int                  depth;
    bool                 no_memory;
} __cccc_bytes_in;

// Room for `size` bytes that something else writes, or NULL if they do not fit.
[[gnu::weak]]
void *__cccc_bytes_room(__cccc_bytes_out *o, size_t size) {
    size_t at = o->length;
    o->length += size;
    return at < o->size && size <= o->size - at ? o->at + at : 0;
}

// The low `size` bytes of `v`, the lowest first.
[[gnu::weak]]
void __cccc_bytes_int(__cccc_bytes_out *o, unsigned long long v, int size) {
    unsigned char *to = __cccc_bytes_room(o, (size_t)size);
    for (int i = 0; to && i < size; i++)
        to[i] = (unsigned char)(v >> 8 * i);
}

// Copies `count` numbers of `size` bytes, turned round on a big-endian machine.
[[gnu::weak]]
void __cccc_bytes_copy(void *to, const void *from, size_t size, size_t count) {
    const unsigned short one = 1;
    if (*(const unsigned char *)&one) {
        if (count)
            memcpy(to, from, size * count);
        return;
    }
    for (size_t i = 0; i < size * count; i++)
        ((unsigned char *)to)[i] =
            ((const unsigned char *)from)[i / size * size + size - 1 - i % size];
}

// `count` numbers of `size` bytes.
[[gnu::weak]]
void __cccc_bytes_numbers(__cccc_bytes_out *o, const void *from, size_t size,
                          long long count) {
    size_t n  = count > 0 ? (size_t)count : 0;
    void  *to = __cccc_bytes_room(o, size * n);
    if (to)
        __cccc_bytes_copy(to, from, size, n);
}

// `count` chars, or without `all` up to a zero before that. A negative count
// without `all` is no limit.
[[gnu::weak]]
void __cccc_bytes_text(__cccc_bytes_out *o, const char *s, long long count,
                       bool all) {
    long long n = all && count > 0 ? count : 0;
    while (!all && (count < 0 || n < count) && s[n])
        n++;
    __cccc_bytes_int(o, (unsigned long long)n, 8);
    __cccc_bytes_numbers(o, s, 1, n);
}

[[gnu::weak]]
int __cccc_bytes_no_memory(__cccc_bytes_in *in) {
    in->no_memory = true;
    return 1;
}

// Back over the `size` bytes just read, which are wrong.
[[gnu::weak]]
int __cccc_bytes_back(__cccc_bytes_in *in, int size) {
    in->at -= size;
    return 1;
}

[[gnu::weak]]
int __cccc_bytes_get(__cccc_bytes_in *in, unsigned long long *v, int size) {
    if (in->end - in->at < size)
        return 1;
    *v = 0;
    for (int i = 0; i < size; i++)
        *v |= (unsigned long long)*in->at++ << 8 * i;
    return 0;
}

[[gnu::weak]]
int __cccc_bytes_take(__cccc_bytes_in *in, void *to, size_t size,
                      long long count) {
    if ((size_t)(in->end - in->at) / size < (size_t)count)
        return 1;
    __cccc_bytes_copy(to, in->at, size, (size_t)count);
    in->at += size * (size_t)count;
    return 0;
}

[[gnu::weak]]
int __cccc_bytes_flag(__cccc_bytes_in *in, bool *v) {
    unsigned long long n;
    if (__cccc_bytes_get(in, &n, 1))
        return 1;
    *v = n;
    return n > 1 ? __cccc_bytes_back(in, 1) : 0;
}

// The number of elements that follow, each of at least `least` bytes here and of
// `size` bytes in memory.
[[gnu::weak]]
int __cccc_bytes_count(__cccc_bytes_in *in, long long *n, size_t least,
                       size_t size) {
    unsigned long long v;
    if (__cccc_bytes_get(in, &v, 8))
        return 1;
    if (v > (size_t)(in->end - in->at) / least ||
        v >= ((size_t)-1 >> 1) / (size ? size : 1))
        return __cccc_bytes_back(in, 8);
    *n = (long long)v;
    return 0;
}

// Stores `count` new zeroed values of `size` bytes in the pointer at `to`.
[[gnu::weak]]
int __cccc_bytes_new(__cccc_bytes_in *in, void *to, long long count,
                     size_t size) {
    void *p = calloc(count ? (size_t)count : 1, size ? size : 1);
    if (!p)
        return __cccc_bytes_no_memory(in);
    memcpy(to, &p, sizeof p);
    return 0;
}

// Text without a zero into the `size` zeroed bytes at `to`, or into new memory
// stored in the pointer at `to` when `size` is negative.
[[gnu::weak]]
int __cccc_bytes_chars(__cccc_bytes_in *in, void *to, long long size) {
    long long n;
    if (__cccc_bytes_count(in, &n, 1, 1))
        return 1;
    if (size >= 0 && n > size)
        return __cccc_bytes_back(in, 8);
    const void *zero = n ? memchr(in->at, 0, (size_t)n) : 0;
    if (zero) {
        in->at = zero;
        return 1;
    }
    if (size < 0) {
        if (__cccc_bytes_new(in, to, n + 1, 1))
            return 1;
        memcpy(&to, to, sizeof to);
    }
    return __cccc_bytes_take(in, to, 1, n);
}

// The size of what a function of one's own wrote, and what it returned.
[[gnu::weak]]
int __cccc_bytes_part(__cccc_bytes_in *in, size_t size, long result) {
    if (result < 0)
        return __cccc_bytes_no_memory(in);
    in->at += !result                        ? size
              : (size_t)result - 1 < size ? (size_t)result - 1
                                          : size;
    return result != 0;
}
#pragma cccc emit end

// How a value is stored.
enum {
    __CCCC_AS_BOOL,
    __CCCC_AS_WHOLE,   // an integer
    __CCCC_AS_REAL,
    __CCCC_AS_TEXT,    // a char array
    __CCCC_AS_LIST,
    __CCCC_AS_POINTER, // a marked one
    __CCCC_AS_STRUCT,  // its members, in place
    __CCCC_AS_MARKED,  // the same bytes, by its own generated function
    __CCCC_AS_OWN,     // by a function written by hand
    __CCCC_AS_LATER,   // a struct that is defined below
};

// The generated function that writes, or reads, the members of `type`, or NULL. Its
// name ends in the hash of their shape.
[[cccc::comptime]]
Obj *__cccc_bytes_inner(Type *type, bool writes) {
    return writes ? TypeMethodSoFar(type, "__cccc_serialize")
                  : TypeStaticMethod(type, "__cccc_deserialize");
}

[[cccc::comptime]]
int __cccc_stored_as(struct __cccc_derive *g, Type *type, const char *name) {
    int kind = TypeKind(type);
    if (TypeIsAtomic(type))
        __cccc_unsupported(g, name, "is _Atomic");
    if (TypeIsVector(type))
        __cccc_unsupported(g, name, "is a vector");
    if (__cccc_is_record(type)) {
        if (TypeSize(type) < 0)
            return __CCCC_AS_LATER;
        if (TypeSame(type, g->walked[0]))
            return __CCCC_AS_MARKED;
        bool writes = g->mark[0] == 's';
        Obj *own  = writes ? TypeMethod(type, g->mark)
                           : TypeStaticMethod(type, g->mark);
        Obj *pair = writes ? TypeStaticMethod(type, g->pair)
                           : TypeMethodSoFar(type, g->pair);
        if (__cccc_has_own(g, type, own, pair, name))
            // Both have to be generated, or the two would expect different bytes.
            return __cccc_bytes_inner(type, writes) &&
                           (!pair || __cccc_bytes_inner(type, !writes))
                       ? __CCCC_AS_MARKED
                       : __CCCC_AS_OWN;
        if (kind == TK_UNION)
            __cccc_unsupported(g, name, "is a union");
        return __CCCC_AS_STRUCT;
    }
    if (kind == TK_ARRAY) {
        if (TypeArrayLen(type) <= 0)
            __cccc_unsupported(g, name, "is an array without a length");
        return __cccc_is_text(TypeBase(type)) ? __CCCC_AS_TEXT : __CCCC_AS_LIST;
    }
    if (__cccc_is_followed(type))
        return __CCCC_AS_POINTER;
    if (kind == TK_PTR)
        __cccc_unsupported(g, name, "is a pointer without @owned or @content");
    if (kind == TK_BLOCK)
        __cccc_unsupported(g, name, "is a block");
    if (kind == TK_BOOL)
        return __CCCC_AS_BOOL;
    if (kind == TK_LDOUBLE ||
        (kind == TK_COMPLEX && TypeKind(TypeBase(type)) == TK_LDOUBLE))
        __cccc_unsupported(g, name,
                           "is a long double, which differs between platforms");
    if (__cccc_is_real(type) || kind == TK_COMPLEX)
        return __CCCC_AS_REAL;
    if (!(kind >= TK_BOOL && kind <= TK_PTR) && kind != TK_BITINT)
        __cccc_unsupported(g, name, "has a type it does not support");
    return __CCCC_AS_WHOLE;
}

// The bytes a number takes.
[[cccc::comptime]]
int __cccc_number_size(Type *type) {
    return TypeKind(type) == TK_BITINT ? (TypeBitWidth(type) + 7) / 8
                                       : TypeSize(type);
}

// Whether an array of `type` has the same bytes in memory.
[[cccc::comptime]]
bool __cccc_is_plain(struct __cccc_derive *g, Type *type, const char *name) {
    int as = __cccc_stored_as(g, type, name);
    return as == __CCCC_AS_REAL ||
           (as == __CCCC_AS_WHOLE && TypeKind(type) != TK_BITINT);
}

// Checks what `m`, marked @owned or @content, points to, and returns its length.
[[cccc::comptime]]
const char *__cccc_target_length(struct __cccc_derive *g, Member *m,
                                 const char *name) {
    if (TypeIsAtomic(MemberType(m)))
        __cccc_unsupported(g, name, "is _Atomic");
    return __cccc_length_name(g, m, name);
}

[[cccc::comptime]]
bool __cccc_is_marked_pointer(Member *m) {
    return MemberHasAttr(m, "owned") || MemberHasAttr(m, "content");
}

// The members of `type` that are stored.
[[cccc::comptime]]
int __cccc_stored_members(struct __cccc_derive *g, Type *type, Member ***members) {
    *members = malloc(512 * sizeof **members);
    return __cccc_collect(g, type, *members, 0,
                          TypeName(type) ? TypeName(type) : "(unnamed)");
}

// The fewest bytes a value can take.
[[cccc::comptime]]
long long __cccc_least(struct __cccc_derive *g, Type *type, const char *name) {
    switch (__cccc_stored_as(g, type, name)) {
    case __CCCC_AS_BOOL:
    case __CCCC_AS_POINTER:
        return 1;
    case __CCCC_AS_WHOLE:
    case __CCCC_AS_REAL:
        return __cccc_number_size(type);
    case __CCCC_AS_LIST:
        return __cccc_least(g, TypeBase(type), name) * TypeArrayLen(type);
    case __CCCC_AS_STRUCT:
    case __CCCC_AS_MARKED: {
        Member  **members;
        long long sum = 0;
        for (int i = __cccc_stored_members(g, type, &members) - 1; i >= 0; i--)
            sum += __cccc_is_marked_pointer(members[i])
                       ? 1
                       : __cccc_least(g, MemberType(members[i]),
                                      MemberName(members[i]));
        return sum;
    }
    default:
        return 8;
    }
}

// The hash of the shape of a struct, or with `name` of any value called that.
[[cccc::comptime]]
unsigned long long __cccc_shape(struct __cccc_derive *g, Type *type,
                                const char *name);

// Adds how a value is stored to `s`.
[[cccc::comptime]]
void __cccc_shape_value(struct __cccc_derive *g, struct __cccc_derive *s,
                        Type *type, const char *name);

[[cccc::comptime]]
void __cccc_shape_target(struct __cccc_derive *g, struct __cccc_derive *s,
                         Type *base, const char *name, const char *count) {
    if (__cccc_is_named(base, "FILE") || __cccc_is_named(base, "DIR"))
        __cccc_unsupported(g, name, "is an open file");
    if (TypeKind(base) == TK_VOID || TypeKind(base) == TK_FUNC)
        __cccc_unsupported(g, name, TypeKind(base) == TK_VOID
                                        ? "points to void"
                                        : "points to a function");
    __cccc_check_target(g, base, name, count);
    if (count && !__cccc_least(g, base, name))
        __cccc_unsupported(g, name, "has elements with nothing to store, so their "
                                    "number cannot be checked");
    __cccc_put(s, count ? "*[]" : "*");
    if (!count && __cccc_is_text(base))
        __cccc_put(s, "text");
    else
        __cccc_shape_value(g, s, base, name);
}

[[cccc::comptime]]
void __cccc_shape_value(struct __cccc_derive *g, struct __cccc_derive *s,
                        Type *type, const char *name) {
    int kind = TypeKind(type), size;
    switch (__cccc_stored_as(g, type, name)) {
    case __CCCC_AS_BOOL:
        __cccc_put(s, "b");
        break;
    case __CCCC_AS_WHOLE:
        size = __cccc_number_size(type);
        if (kind == TK_ENUM)
            __CCCC_PUT(s, "e%d", size);
        else if (kind == TK_BITINT)
            __CCCC_PUT(s, "%cb%d", TypeIsUnsigned(type) ? 'u' : 'i',
                       TypeBitWidth(type));
        else
            __CCCC_PUT(s, "%c%d", TypeIsUnsigned(type) ? 'u' : 'i', size);
        break;
    case __CCCC_AS_REAL:
        __CCCC_PUT(s, "%c%d", kind == TK_COMPLEX ? 'c' : 'f', TypeSize(type));
        break;
    case __CCCC_AS_TEXT:
        __CCCC_PUT(s, "text%d", TypeArrayLen(type));
        break;
    case __CCCC_AS_LIST:
        __CCCC_PUT(s, "[%d]", TypeArrayLen(type));
        __cccc_shape_value(g, s, TypeBase(type), __cccc_format("%s[]", name));
        break;
    case __CCCC_AS_POINTER:
        __cccc_shape_target(g, s, TypeBase(type), name, 0);
        break;
    case __CCCC_AS_STRUCT:
        __CCCC_PUT(s, "{%016llx}", __cccc_shape(g, type, 0));
        break;
    case __CCCC_AS_MARKED:
        if (TypeSame(type, g->walked[0]))
            __cccc_put(s, "self");
        else
            __CCCC_PUT(s, "{%s}",
                       strrchr(ObjName(__cccc_bytes_inner(type, g->mark[0] == 's')), '_') + 1);
        break;
    case __CCCC_AS_OWN:
        __CCCC_PUT(s, "own %s", TypeName(type));
        break;
    case __CCCC_AS_LATER:
        __CCCC_PUT(s, "later %s", TypeCName(type));
        break;
    }
    __cccc_put(s, ";");
}

[[cccc::comptime]]
unsigned long long __cccc_shape(struct __cccc_derive *g, Type *type,
                                const char *name) {
    struct __cccc_derive s = {0};
    if (name) {
        __cccc_shape_value(g, &s, type, name);
    } else {
        __cccc_put(&s, "struct;");
        __cccc_enter_struct(g, type, TypeName(type) ? TypeName(type) : "(unnamed)");
        Member **members;
        int      count = __cccc_stored_members(g, type, &members);
        for (int i = 0; i < count; i++) {
            Member     *m     = members[i];
            const char *field = MemberName(m);
            __CCCC_PUT(&s, "%s:", field);
            if (__cccc_is_marked_pointer(m))
                __cccc_shape_target(g, &s, TypeBase(MemberType(m)), field,
                                    __cccc_target_length(g, m, field));
            else
                __cccc_shape_value(g, &s, MemberType(m), field);
            if (MemberIsBitfield(m))
                __CCCC_PUT(&s, "%d bits;", MemberBitfieldWidth(m));
        }
        g->depth--;
    }
    unsigned long long hash = 0xcbf29ce484222325ull;
    for (const char *p = s.text; *p; p++)
        hash = (hash ^ (unsigned char)*p) * 0x100000001b3ull;
    return hash;
}

// Whether the member at `a` is the link of the list a loop follows already.
[[cccc::comptime]]
bool __cccc_is_link(struct __cccc_derive *g, const char *a) {
    return g->list && strchr(a, '>') && !strcmp(strchr(a, '>') + 1, g->list);
}

// The function being written has the struct, a pointer, as $1, and the
// `__cccc_bytes_out *` or `__cccc_bytes_in *` as $2.

[[cccc::comptime]]
void __cccc_store_value(struct __cccc_derive *g, Type *type, const char *a,
                        const char *name);

[[cccc::comptime]]
void __cccc_store_members(struct __cccc_derive *g, Type *type, const char *in,
                          const char *name);

[[cccc::comptime]]
void __cccc_store_list(struct __cccc_derive *g, Type *base, const char *a,
                       const char *name, const char *count) {
    if (__cccc_is_plain(g, base, name)) {
        int parts = TypeKind(base) == TK_COMPLEX ? 2 : 1;
        __CCCC_PUT(g, "__cccc_bytes_numbers($2, (const void *)%s, %d, %d * (%s));",
                   a, TypeSize(base) / parts, parts, count);
        return;
    }
    int id = g->loops++;
    __CCCC_PUT(g, "for (long long i%d = 0; i%d < %s; i%d++) {", id, id, count, id);
    __cccc_store_value(g, base, __cccc_format("%s[i%d]", a, id),
                       __cccc_format("%s[]", name));
    __cccc_put(g, "}");
}

// What the pointer `a` leads to: `count` elements, or a string or one value when
// that is NULL.
[[cccc::comptime]]
void __cccc_store_target(struct __cccc_derive *g, Type *base, const char *a,
                         const char *name, const char *count) {
    const char *link = __cccc_list_member(g, base, a, count);
    if (link) {
        int id = g->loops++, depth = g->depth;
        __CCCC_PUT(g, "for (__typeof__($1) s%d = %s; s%d; s%d = s%d->%s) {"
                      "  __cccc_bytes_int($2, 1, 1);",
                   id, a, id, id, id, link);
        g->depth = 1;
        g->list  = link;
        __cccc_store_members(g, base, __cccc_format("s%d->", id), "");
        g->list  = 0;
        g->depth = depth;
        __cccc_put(g, "} __cccc_bytes_int($2, 0, 1);");
        return;
    }
    __CCCC_PUT(g, "__cccc_bytes_int($2, %s ? 1 : 0, 1); if (%s) {", a, a);
    if (__cccc_is_text(base)) {
        __CCCC_PUT(g, "__cccc_bytes_text($2, (const char *)%s, %s, %s);", a,
                   count ? count : "-1", count ? "true" : "false");
    } else if (count) {
        __CCCC_PUT(g, "__cccc_bytes_int($2, (unsigned long long)(%s > 0 ? %s : 0),"
                      "                 8);",
                   count, count);
        __cccc_store_list(g, base, a, name, count);
    } else if (__cccc_stored_as(g, base, name) == __CCCC_AS_LATER) {
        // Its own function comes with its definition.
        char *callee = __cccc_format("%s_serialize", TypeCName(base));
        Obj  *own    = FnPrototype(callee, GetType("size_t"));
        if (!TypeParamCount(ObjType(own))) {
            FnAddParam(own, "a", __cccc_unkept(MakePointer(MakeConst(base))));
            FnAddParam(own, "b", __cccc_unkept(MakePointer(GetType("void"))));
            FnAddParam(own, "c", GetType("size_t"));
        }
        PublishNode(own);
        __CCCC_PUT(g, "size_t at = $2->length < $2->size ? $2->length : $2->size;"
                      "$2->length += %s(%s, $2->size ? $2->at + at : 0,"
                      "                 $2->size - at);",
                   callee, a);
    } else {
        __cccc_store_value(g, base, __cccc_format("(*%s)", a), name);
    }
    __cccc_put(g, "}");
}

[[cccc::comptime]]
void __cccc_store_value(struct __cccc_derive *g, Type *type, const char *a,
                        const char *name) {
    int size = __cccc_number_size(type);
    switch (__cccc_stored_as(g, type, name)) {
    case __CCCC_AS_BOOL:
        __CCCC_PUT(g, "__cccc_bytes_int($2, %s ? 1 : 0, 1);", a);
        break;
    case __CCCC_AS_WHOLE:
        if (size <= 8) {
            __CCCC_PUT(g, "__cccc_bytes_int($2, (unsigned long long)%s, %d);", a,
                       size);
            break;
        }
        __CCCC_PUT(g, "{ %s _BitInt(%d) v = %s;",
                   TypeIsUnsigned(type) ? "unsigned" : "signed", size * 8, a);
        for (int at = 0; at < size; at += 8)
            __CCCC_PUT(g, "__cccc_bytes_int($2, (unsigned long long)(v >> %d), %d);",
                       at * 8, size - at < 8 ? size - at : 8);
        __cccc_put(g, "}");
        break;
    case __CCCC_AS_REAL: {
        int parts = TypeKind(type) == TK_COMPLEX ? 2 : 1;
        __CCCC_PUT(g, "__cccc_bytes_numbers($2, (const void *)&%s, %d, %d);", a,
                   size / parts, parts);
        break;
    }
    case __CCCC_AS_TEXT:
        __CCCC_PUT(g, "__cccc_bytes_text($2, (const char *)%s, %d, false);", a,
                   TypeArrayLen(type));
        break;
    case __CCCC_AS_LIST:
        __cccc_store_list(g, TypeBase(type), a, name,
                          __cccc_format("%d", TypeArrayLen(type)));
        break;
    case __CCCC_AS_POINTER:
        __cccc_store_target(g, TypeBase(type), a, name, 0);
        break;
    case __CCCC_AS_STRUCT:
        __cccc_enter_struct(g, type, name);
        __cccc_store_members(g, type, __cccc_format("%s.", a),
                             __cccc_format("%s.", name));
        g->depth--;
        break;
    case __CCCC_AS_MARKED:
        __CCCC_PUT(g, "%s(&%s, $2);",
                   TypeSame(type, g->walked[0])
                       ? ObjName(g->fn)
                       : ObjName(__cccc_bytes_inner(type, g->mark[0] == 's')),
                   a);
        break;
    default: {
        Type *fn = ObjType(TypeMethod(type, g->mark));
        if (TypeParamCount(fn) != 3 ||
            !TypeSame(TypeParamAt(fn, 1), MakePointer(GetType("void"))) ||
            TypeKind(TypeReturnType(fn)) == TK_VOID)
            __CCCC_ERROR(g, "'%s' is a '%s', whose own '%s' has to be size_t %s("
                            "const %s *, void *, size_t)",
                         g->mark, name, TypeName(type), g->mark,
                         ObjName(TypeMethod(type, g->mark)), TypeName(type));
        __CCCC_PUT(g, "{ size_t size = %s.serialize(0, 0);"
                      "  __cccc_bytes_int($2, size, 8);"
                      "  void *to = __cccc_bytes_room($2, size);"
                      "  if (to) %s.serialize(to, size); }",
                   a, a);
    }
    }
}

// The members of the struct at `in`, as `$1->`.
[[cccc::comptime]]
void __cccc_store_members(struct __cccc_derive *g, Type *type, const char *in,
                          const char *name) {
    Member **members;
    int      count = __cccc_stored_members(g, type, &members);
    for (int i = 0; i < count; i++) {
        Member     *m      = members[i];
        const char *a      = __cccc_format("%s%s", in, MemberName(m));
        const char *called = __cccc_format("%s%s", name, MemberName(m));
        if (__cccc_is_link(g, a))
            continue;
        if (!__cccc_is_marked_pointer(m)) {
            __cccc_store_value(g, MemberType(m), a, called);
            continue;
        }
        const char *length = __cccc_target_length(g, m, called);
        __cccc_store_target(g, TypeBase(MemberType(m)), a, called,
                            length ? __cccc_format("(long long)%s%s", in, length)
                                   : 0);
    }
}

[[cccc::comptime]]
void __cccc_load_value(struct __cccc_derive *g, Type *type, const char *to,
                       const char *name);

[[cccc::comptime]]
void __cccc_load_members(struct __cccc_derive *g, Type *type, const char *in,
                         const char *name);

// Reads an integer. With `array`, `to` is the length of that array, if there is
// one, and has to agree with the elements it has.
[[cccc::comptime]]
void __cccc_load_whole(struct __cccc_derive *g, Type *type, const char *to,
                       bool bits, const char *array) {
    int         size = __cccc_number_size(type);
    bool        without = TypeIsUnsigned(type);
    char       *cast = __cccc_cast_like(to, bits);
    const char *wide = size <= 8 ? "long long" : __cccc_format("_BitInt(%d)", size * 8);
    __CCCC_PUT(g, "{ unsigned %s v = 0; unsigned long long p;", wide);
    for (int at = 0; at < size; at += 8)
        __CCCC_PUT(g, "if (__cccc_bytes_get($2, &p, %d)) %s"
                      "v |= (unsigned %s)p << %d;",
                   size - at < 8 ? size - at : 8,
                   at ? __cccc_format("return __cccc_bytes_back($2, %d);", at)
                      : "return 1;",
                   wide, at * 8);
    const char *value = "v";
    if (!without) {
        int up = size < 8 ? 64 - size * 8 : 0;
        __CCCC_PUT(g, "signed %s s = (signed %s)(v << %d) >> %d;", wide, wide, up,
                   up);
        value = "s";
    }
    // What it was is put back, since destroy may need it.
    __CCCC_PUT(g, "__typeof__(%s + 0) had = %s; %s = %s%s;"
                  "if ((%s %s)%s != %s",
               to, to, to, cast, value, without ? "unsigned" : "signed", wide, to,
               value);
    if (array)
        __CCCC_PUT(g, "|| (%s && (%s > 0 ? %s : 0) != had)", array, value, value);
    char *out = __cccc_out_of_range(g, type, to, bits, 0);
    if (out)
        __CCCC_PUT(g, "|| %s", out);
    __CCCC_PUT(g, ") { %s = %shad; return __cccc_bytes_back($2, %d); } }", to, cast,
               size);
}

[[cccc::comptime]]
void __cccc_load_list(struct __cccc_derive *g, Type *base, const char *to,
                      const char *name, const char *count) {
    if (__cccc_is_plain(g, base, name)) {
        int parts = TypeKind(base) == TK_COMPLEX ? 2 : 1;
        __CCCC_PUT(g, "if (__cccc_bytes_take($2, (void *)%s, %d, %d * (%s)))"
                      "  return 1;",
                   to, TypeSize(base) / parts, parts, count);
        int   k   = g->loops++;
        char *out = __cccc_out_of_range(g, base, __cccc_format("%s[i%d]", to, k),
                                        false, 0);
        if (out)
            __CCCC_PUT(g, "for (long long i%d = 0; i%d < %s; i%d++) if (%s)"
                          "  { $2->at -= (size_t)(%s - i%d) * sizeof *%s;"
                          "    return 1; }",
                       k, k, count, k, out, count, k, to);
        return;
    }
    int id = g->loops++;
    __CCCC_PUT(g, "for (long long i%d = 0; i%d < %s; i%d++) {", id, id, count, id);
    __cccc_load_value(g, base, __cccc_format("%s[i%d]", to, id),
                      __cccc_format("%s[]", name));
    __cccc_put(g, "}");
}

// Reads what the pointer `to`, which is NULL, will lead to. `length` is where the
// number of elements goes, or with `known` is, if it is an array.
[[cccc::comptime]]
void __cccc_load_target(struct __cccc_derive *g, Type *base, const char *to,
                        const char *name, const char *length, const char *cast,
                        bool known) {
    int         id   = g->loops++;
    const char *link = __cccc_list_member(g, base, to, length);
    if (link) {
        int depth = g->depth;
        __CCCC_PUT(g, "{ __typeof__($1) last%d = $1; for (;;) { bool some;"
                      "  if (__cccc_bytes_flag($2, &some)) return 1;"
                      "  if (!some) break;"
                      "  if (__cccc_bytes_new($2, (void *)&last%d->%s, 1,"
                      "                       sizeof *last%d)) return 1;"
                      "  last%d = (__typeof__($1))last%d->%s;",
                   id, id, link, id, id, id, link);
        g->depth = 1;
        g->list  = link;
        __cccc_load_members(g, base, __cccc_format("last%d->", id), "");
        g->list  = 0;
        g->depth = depth;
        __cccc_put(g, "} }");
        return;
    }
    __CCCC_PUT(g, "bool some%d; if (__cccc_bytes_flag($2, &some%d)) return 1;"
                  "if (some%d) {",
               id, id, id);
    if (length) {
        char *n = __cccc_format("n%d", id);
        __CCCC_PUT(g, "long long %s; if (__cccc_bytes_count($2, &%s, %lld,"
                      "  sizeof *%s)) return 1;",
                   n, n, __cccc_least(g, base, name), to);
        if (known)
            __CCCC_PUT(g, "if ((%s > 0 ? %s : 0) != %s)"
                          "  return __cccc_bytes_back($2, 8);",
                       length, length, n);
        else
            __CCCC_PUT(g, "%s = %s%s; if ((long long)%s != %s)"
                          "  return __cccc_bytes_back($2, 8);",
                       length, cast, n, length, n);
        bool text = __cccc_is_text(base);
        __CCCC_PUT(g, "if (__cccc_bytes_new($2, (void *)&%s, %s%s, sizeof *%s))"
                      "  return 1;",
                   to, n, text ? " + 1" : "", to);
        __cccc_load_list(g, base, to, name, n);
    } else if (__cccc_is_text(base)) {
        __CCCC_PUT(g, "if (__cccc_bytes_chars($2, (void *)&%s, -1)) return 1;", to);
    } else if (__cccc_stored_as(g, base, name) == __CCCC_AS_LATER) {
        // Its own function comes with its definition.
        char *callee = __cccc_format("__cccc_%s_load", TypeCName(base));
        Obj  *load   = FnPrototype(callee, GetType("int"));
        if (!TypeParamCount(ObjType(load))) {
            FnAddParam(load, "a", __cccc_unkept(MakePointer(GetType("void"))));
            FnAddParam(load, "b",
                       __cccc_unkept(MakePointer(GetType("__cccc_bytes_in"))));
        }
        PublishNode(load);
        __CCCC_PUT(g, "if (%s((void *)&%s, $2)) return 1;", callee, to);
    } else {
        __CCCC_PUT(g, "if (__cccc_bytes_new($2, (void *)&%s, 1, sizeof *%s))"
                      "  return 1;",
                   to, to);
        __cccc_load_value(g, base, __cccc_format("(*%s)", to), name);
    }
    __cccc_put(g, "}");
}

[[cccc::comptime]]
void __cccc_load_value(struct __cccc_derive *g, Type *type, const char *to,
                       const char *name) {
    int as = __cccc_stored_as(g, type, name);
    if (as == __CCCC_AS_POINTER && !ParamHasAttr(type, "owned"))
        __cccc_unsupported(g, name, "is @content, and nothing would free what is "
                                    "read; make it @owned");
    if (TypeIsConst(type) && TypeKind(type) != TK_ARRAY)
        to = __cccc_plain(to);
    int size = __cccc_number_size(type);
    switch (as) {
    case __CCCC_AS_BOOL:
        __CCCC_PUT(g, "{ bool v; if (__cccc_bytes_flag($2, &v)) return 1; %s = v; }",
                   to);
        break;
    case __CCCC_AS_WHOLE:
        __cccc_load_whole(g, type, to, false, 0);
        break;
    case __CCCC_AS_REAL: {
        int parts = TypeKind(type) == TK_COMPLEX ? 2 : 1;
        __CCCC_PUT(g, "if (__cccc_bytes_take($2, (void *)&%s, %d, %d)) return 1;",
                   to, size / parts, parts);
        char *out = __cccc_out_of_range(g, type, to, false, 0);
        if (out)
            __CCCC_PUT(g, "if (%s) return __cccc_bytes_back($2, %d);", out, size);
        break;
    }
    case __CCCC_AS_TEXT:
        __CCCC_PUT(g, "if (__cccc_bytes_chars($2, (void *)%s, %d)) return 1;", to,
                   TypeArrayLen(type));
        break;
    case __CCCC_AS_LIST:
        __cccc_load_list(g, TypeBase(type), to, name,
                         __cccc_format("%d", TypeArrayLen(type)));
        break;
    case __CCCC_AS_POINTER:
        __cccc_put(g, "{");
        __cccc_load_target(g, TypeBase(type), to, name, 0, 0, false);
        __cccc_put(g, "}");
        break;
    case __CCCC_AS_STRUCT:
        __cccc_enter_struct(g, type, name);
        __cccc_load_members(g, type, __cccc_format("%s.", to),
                            __cccc_format("%s.", name));
        g->depth--;
        break;
    case __CCCC_AS_MARKED:
        __CCCC_PUT(g, "if (%s(&%s, $2)) return 1;",
                   TypeSame(type, g->walked[0])
                       ? ObjName(g->fn)
                       : ObjName(__cccc_bytes_inner(type, g->mark[0] == 's')),
                   to);
        break;
    default: {
        Obj  *own = TypeStaticMethod(type, g->mark);
        Type *fn  = ObjType(own);
        if (TypeParamCount(fn) != 3 ||
            !TypeSame(TypeParamAt(fn, 0),
                      MakePointer(MakeConst(GetType("void")))) ||
            !TypeSame(TypeParamAt(fn, 2), MakePointer(type)) ||
            TypeKind(TypeReturnType(fn)) == TK_VOID)
            __CCCC_ERROR(g, "'%s' is a '%s', whose own '%s' has to be long %s("
                            "const void *, size_t, %s *)",
                         g->mark, name, TypeName(type), g->mark, ObjName(own),
                         TypeName(type));
        __CCCC_PUT(g, "{ long long size;"
                      "  if (__cccc_bytes_count($2, &size, 1, 1) ||"
                      "      __cccc_bytes_part($2, (size_t)size,"
                      "                        (long)%s($2->at, (size_t)size, &%s)))"
                      "    return 1; }",
                   ObjName(own), to);
    }
    }
}

// Reads the members of the zeroed struct at `in`, as `$1->`.
[[cccc::comptime]]
void __cccc_load_members(struct __cccc_derive *g, Type *type, const char *in,
                         const char *name) {
    Member **members;
    int      count    = __cccc_stored_members(g, type, &members);
    int     *array_of = malloc((count + 1) * sizeof *array_of);
    bool    *unlisted = malloc((count + 1) * sizeof *unlisted);
    __cccc_pair_lengths(g, members, count, name, array_of, unlisted);
    __cccc_read_skipped(g, type, in, name);
    for (int i = 0; i < count; i++) {
        Member     *m      = members[i];
        const char *to     = __cccc_format("%s%s", in, MemberName(m));
        const char *called = __cccc_format("%s%s", name, MemberName(m));
        bool        bits   = MemberIsBitfield(m);
        g->member          = m;
        if (__cccc_is_link(g, to))
            continue;
        if (!__cccc_is_marked_pointer(m)) {
            if (bits && TypeIsConst(MemberType(m)))
                __cccc_unsupported(g, called, "is a const bit-field");
            if (__cccc_stored_as(g, MemberType(m), called) != __CCCC_AS_WHOLE) {
                __cccc_load_value(g, MemberType(m), to, called);
                continue;
            }
            const char *array =
                array_of[i] >= 0 && array_of[i] < i
                    ? __cccc_format("%s%s", in, MemberName(members[array_of[i]]))
                    : 0;
            if (TypeIsConst(MemberType(m)))
                to = __cccc_plain(to);
            __cccc_load_whole(g, MemberType(m), to, bits, array);
            continue;
        }
        if (!MemberHasAttr(m, "owned"))
            __cccc_unsupported(g, called, "is @content, and nothing would free "
                                          "what is read; make it @owned");
        if (MemberHasAttr(m, "free_with"))
            __cccc_unsupported(g, called, "is @free_with, and is read with malloc");
        const char *length = __cccc_target_length(g, m, called), *cast = 0;
        bool        known = false;
        if (length) {
            for (int k = 0; k < i; k++)
                known |= array_of[k] == i;
            Member *n = __cccc_find(type, length);
            length = __cccc_length_target(g, n, __cccc_format("%s%s", in, length));
            cast   = __cccc_cast_like(length, MemberIsBitfield(n));
        }
        __cccc_put(g, "{");
        __cccc_load_target(g, TypeBase(MemberType(m)), to, called, length, cast,
                           known);
        __cccc_put(g, "}");
    }
}

// Starts the function for what comes after the hash, with that at the end of its
// name.
[[cccc::comptime]]
void __cccc_bytes_begin(struct __cccc_derive *g, Type *type,
                        unsigned long long hash) {
    bool writes = g->mark[0] == 's';
    g->fn = MakeFunction(__cccc_format("__cccc_%s_%s_%016llx", g->type_name,
                                       g->mark, hash),
                         GetType(writes ? "void" : "int"));
    FnAddParam(g->fn, "a",
               __cccc_unkept(MakePointer(writes ? MakeConst(type) : type)));
    FnAddParam(g->fn, "b",
               __cccc_unkept(MakePointer(GetType(writes ? "__cccc_bytes_out"
                                                        : "__cccc_bytes_in"))));
}

// The bodies of that function, for a struct with `members` or any other value, and
// of `whole`, which adds the hash.
[[cccc::comptime]]
void __cccc_bytes_write_function(struct __cccc_derive *g, Obj *whole, Type *type,
                           bool members, unsigned long long hash) {
    g->depth = 1;
    __cccc_put(g, "{");
    if (members)
        __cccc_store_members(g, type, "$1->", "");
    else
        __cccc_store_value(g, type, "(*$1)", "value");
    __cccc_put(g, "}");
    __cccc_derive_body(g);
    WithFn(whole) {
        FnSetBody(whole,
                  Quote(__cccc_format("{ __cccc_bytes_out o = {$2, $2 ? $3 : 0};"
                                      "  __cccc_bytes_int(&o, %lluull, 8);"
                                      "  %s($1, &o); return o.length; }",
                                      hash, ObjName(g->fn)),
                        MakeParamRef(whole, "a"), MakeParamRef(whole, "b"),
                        MakeParamRef(whole, "c")));
    }
}

// Reads the hash from the `__cccc_bytes_in *` `in` into `failed`.
[[cccc::comptime]]
char *__cccc_check_hash(const char *in, unsigned long long hash) {
    return __cccc_format("unsigned long long shape;"
                         "int failed = __cccc_bytes_get(%s, &shape, 8);"
                         "if (!failed && shape != %lluull)"
                         "  failed = __cccc_bytes_back(%s, 8);",
                         in, hash, in);
}

// The same for reading. `release` frees what the value `t` owns.
[[cccc::comptime]]
void __cccc_bytes_read_function(struct __cccc_derive *g, Obj *whole, Type *type,
                                bool members, unsigned long long hash,
                                const char *release) {
    g->depth = 1;
    __cccc_put(g, "{ if ($2->depth == 1000) return 1; $2->depth++;");
    if (members)
        __cccc_load_members(g, type, "$1->", "");
    else
        __cccc_load_value(g, type, "(*$1)", "value");
    __cccc_put(g, "$2->depth--; return 0; }");
    __cccc_derive_body(g);
    WithFn(whole) {
        FnSetBody(whole,
                  Quote(__cccc_format(
                            "{ __cccc_bytes_in in = {$1,"
                            "      $2 ? (const unsigned char *)$1 + $2 : $1};"
                            "  __typeof__(*$3) t;"
                            "  __builtin_memset((void *)&t, 0, sizeof t); %s"
                            "  if (!failed) failed = %s(&t, &in) || in.at != in.end;"
                            "  if (failed) { %s return in.no_memory ? -1"
                            "      : in.at - (const unsigned char *)$1 + 1; }"
                            "  __builtin_memcpy((void *)$3, (const void *)&t,"
                            "                   sizeof t);"
                            "  return 0; }",
                            __cccc_check_hash("&in", hash), ObjName(g->fn),
                            release),
                        MakeParamRef(whole, "a"), MakeParamRef(whole, "b"),
                        MakeParamRef(whole, "c")));
    }
}

[[cccc::comptime]]
Obj *__cccc_whole_function(const char *name, Type *type, bool writes) {
    Type *bytes = GetType("void");
    Obj  *fn    = MakeFunction(name, GetType(writes ? "size_t" : "long"));
    if (writes)
        FnAddParam(fn, "a", __cccc_unkept(MakePointer(MakeConst(type))));
    FnAddParam(fn, writes ? "b" : "a",
               __cccc_unkept(MakePointer(writes ? bytes : MakeConst(bytes))));
    FnAddParam(fn, writes ? "c" : "b", GetType("size_t"));
    if (!writes)
        FnAddParam(fn, "c", __cccc_unkept(MakePointer(type)));
    return fn;
}

[[cccc::comptime(attribute("serialize"))]] void
__cccc_serialize(AttrTarget *target) {
    struct __cccc_derive g = {
        .mark = "serialize", .pair = "deserialize", .skip = "serialize"};
    Type *type  = __cccc_derive_target(&g, target);
    Obj  *whole = __cccc_whole_function(
        __cccc_format("%s_serialize", g.type_name), type, true);
    AddAttribute(whole, "gnu::weak");
    PublishNode(whole);
    RegisterMethod(whole, type, g.mark);
    g.walked[0]             = type;
    unsigned long long hash = __cccc_shape(&g, type, 0);
    __cccc_bytes_begin(&g, type, hash);
    AddAttribute(g.fn, "gnu::weak");
    PublishNode(g.fn);
    RegisterMethod(g.fn, type, "__cccc_serialize");
    __cccc_bytes_write_function(&g, whole, type, true, hash);
}

[[cccc::comptime(attribute("deserialize"))]] void
__cccc_deserialize(AttrTarget *target) {
    struct __cccc_derive g = {
        .mark = "deserialize", .pair = "serialize", .skip = "serialize"};
    Type *type  = __cccc_derive_target(&g, target);
    Obj  *whole = __cccc_whole_function(
        __cccc_format("%s_deserialize", g.type_name), type, false);
    AddAttribute(whole, "gnu::weak");
    PublishNode(whole);
    RegisterStaticMethod(whole, type, g.mark);
    g.walked[0]             = type;
    unsigned long long hash = __cccc_shape(&g, type, 0);
    __cccc_bytes_begin(&g, type, hash);
    AddAttribute(g.fn, "gnu::weak");
    PublishNode(g.fn);
    RegisterStaticMethod(g.fn, type, "__cccc_deserialize");
    __cccc_bytes_read_function(&g, whole, type, true, hash,
                               __cccc_release_call(&g, type));

    // For a struct that owns one of these before its definition.
    Obj *load =
        MakeFunction(__cccc_format("__cccc_%s_load", g.type_name), GetType("int"));
    FnAddParam(load, "a", __cccc_unkept(MakePointer(GetType("void"))));
    FnAddParam(load, "b", __cccc_unkept(MakePointer(GetType("__cccc_bytes_in"))));
    AddAttribute(load, "gnu::weak");
    PublishNode(load);
    WithFn(load) {
        FnSetBody(load,
                  Quote(__cccc_format(
                            "{ %s if (failed || __cccc_bytes_new($2, $1, 1, sizeof(%s%s)))"
                            "    return 1;"
                            "  void *p; __builtin_memcpy(&p, $1, sizeof p);"
                            "  return %s(p, $2); }",
                            __cccc_check_hash("$2", hash),
                            AttrTargetKind(target) == ATTR_TARGET_TYPEDEF ? ""
                                                                          : "struct ",
                            g.type_name, ObjName(g.fn)),
                        MakeParamRef(load, "a"), MakeParamRef(load, "b")));
    }
}

[[cccc::comptime(attribute("binary"))]] void
__cccc_binary(AttrTarget *target) {
    __cccc_serialize(target);
    __cccc_deserialize(target);
}

// The function that serializes or deserializes any `type`: its own, or a static one,
// since another file can have a different type with the same hash.
[[cccc::comptime]]
Obj *__cccc_bytes_function(Type *type, bool writes) {
    struct __cccc_derive g = {.mark      = writes ? "serialize" : "deserialize",
                              .pair      = writes ? "deserialize" : "serialize",
                              .skip      = "serialize",
                              .type_name = "value"};
    const char *called = writes ? "Serialize" : "Deserialize";
    if (!type)
        MacroErrorAt(0, "%s: the type is NULL", called);
    type     = TypeUnqualified(type);
    Obj *own = !__cccc_is_record(type) ? 0
               : writes                ? TypeMethod(type, g.mark)
                                       : TypeStaticMethod(type, g.mark);
    if (own)
        return own;
    if (TypeKind(type) == TK_VOID || TypeKind(type) == TK_FUNC || TypeSize(type) < 0)
        MacroErrorAt(0, "%s: the type is not complete", called);
    bool members = __cccc_stored_as(&g, type, "value") == __CCCC_AS_STRUCT;
    g.walked[0]             = type;
    g.depth                 = !members;
    unsigned long long hash = __cccc_shape(&g, type, members ? 0 : "value");
    Obj               *whole;
    char              *name;
    for (int i = 0;; i++) {
        name  = __cccc_format("__cccc_%s_%016llx_%d", g.mark, hash, i);
        whole = FindGlobal(name);
        if (!whole)
            break;
        if (TypeSame(TypeBase(TypeParamAt(ObjType(whole), writes ? 0 : 2)), type)) {
            PublishNode(whole); // in this block too
            return whole;
        }
    }
    g.type_name = name + strlen("__cccc_");
    whole       = __cccc_whole_function(name, type, writes);
    FnSetStatic(whole, true);
    PublishNode(whole);
    __cccc_bytes_begin(&g, type, hash);
    FnSetStatic(g.fn, true);
    PublishNode(g.fn);
    if (writes) {
        __cccc_bytes_write_function(&g, whole, type, members, hash);
        return whole;
    }
    struct __cccc_derive r = {.mark = "destroy", .changes = true};
    __cccc_put(&r, "");
    __cccc_release(&r, type, "t", "value");
    __cccc_bytes_read_function(&g, whole, type, members, hash, r.text);
    return whole;
}

// An expression with the bytes of `value`, a `type` with an address, in the `size`
// bytes at `buf`. As a size_t, it is the size all of it needs.
[[cccc::comptime]]
Node *Serialize(Type *type, Node *value, Node *buf, Node *size) {
    int kind = NodeKind(value);
    if (kind == NK_NUM || kind == NK_FUNCALL || kind == NK_CAST ||
        (kind <= NK_LOGOR && kind != NK_MEMBER && kind != NK_DEREF) ||
        (kind == NK_MEMBER && MemberIsBitfield(NodeMember(value))))
        MacroErrorAt(value, "Serialize needs a value with an address, such as a "
                            "variable");
    return Quote(__cccc_format("%s(&($1), (void *)($2), $3)",
                               ObjName(__cccc_bytes_function(type, true))),
                 value, buf, size);
}

// An expression that reads them into the `type` that `out` points to. It is 0, the
// position of a mistake counted from 1, or -1 without memory.
[[cccc::comptime]]
Node *Deserialize(Type *type, Node *buf, Node *size, Node *out) {
    return Quote(__cccc_format("%s((const void *)($1), $2, $3)",
                               ObjName(__cccc_bytes_function(type, false))),
                 buf, size, out);
}

#endif // __CCCC_DERIVE_BINARY_H
