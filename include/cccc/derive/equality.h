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
 * @file derive/equality.h
 * @brief Equality and hashing for structs, member by member.
 *
 * | Mark | Defines, for a struct `T` |
 * |---|---|
 * | `@equals` | `bool T_equals(const T *a, const T *b)`, `a == b`, `a.equals(&b)` |
 * | `@hash` | `unsigned long long T_hash(const T *a)`, `a.hash()` |
 * | `@hashable` | both |
 * | `@equals_skip` | on a member: left out of both |
 */

#ifndef __CCCC_DERIVE_EQUALITY_H
#define __CCCC_DERIVE_EQUALITY_H

#include <cccc/derive/common.h>
#ifdef __CCCC__
#pragma cccc comptime
#endif

#pragma cccc emit begin
// `count` chars are the same; without `all`, up to a zero before that. A
// negative `count` is no limit.
[[gnu::weak]]
int __cccc_text_equals(const char *a, const char *b, long long count, int all) {
    for (long long i = 0; count < 0 || i < count; i++) {
        if (a[i] != b[i])
            return 0;
        if (!a[i] && !all)
            break;
    }
    return 1;
}

[[gnu::weak]]
unsigned long long __cccc_hash_int(unsigned long long hash,
                                   unsigned long long value) {
    for (int i = 0; i < 64; i += 8)
        hash = (hash ^ (value >> i & 255)) * 1099511628211ull;
    return hash;
}

[[gnu::weak]]
unsigned long long __cccc_hash_double(unsigned long long hash, double value) {
    union { double d; unsigned long long bits; } u = {value + 0.0}; // -0.0 == 0.0
    return __cccc_hash_int(hash, u.bits);
}

[[gnu::weak]]
unsigned long long __cccc_hash_text(unsigned long long hash, const char *s,
                                    long long count, int all) {
    for (long long i = 0; (count < 0 || i < count) && (all || s[i]); i++)
        hash = (hash ^ (unsigned char)s[i]) * 1099511628211ull;
    return (hash ^ 256) * 1099511628211ull; // "ab", "c" is not "a", "bc"
}
#pragma cccc emit end

[[cccc::comptime]]
void __cccc_equals_scalar(struct __cccc_derive *g, Type *type, const char *a,
                          const char *b, const char *name) {
    // Written so that no warning about comparing floats points here.
    if (TypeKind(type) == TK_COMPLEX)
        for (int part = 0; part < 2; part++) {
            const char *x = __cccc_complex_part(type, a, part);
            const char *y = __cccc_complex_part(type, b, part);
            __CCCC_PUT(g, "if (!(%s <= %s && %s >= %s)) return 0;", x, y, x, y);
        }
    else if (__cccc_is_real(type))
        __CCCC_PUT(g, "if (!(%s <= %s && %s >= %s)) return 0;", a, b, a, b);
    else
        __CCCC_PUT(g, "if (%s != %s) return 0;", a, b);
}

[[cccc::comptime]]
void __cccc_equals_string(struct __cccc_derive *g, const char *a, const char *b,
                          const char *count, bool all) {
    __CCCC_PUT(g, "if (!__cccc_text_equals(%s, %s, %s, %d)) return 0;", a, b,
               count ? count : "-1", all);
}

[[cccc::comptime]]
bool __cccc_equals_own(struct __cccc_derive *g, Type *type, const char *a,
                       const char *b, const char *name) {
    if (TypeSize(type) < 0) {
        __CCCC_PUT(g, "if (!%s(%s, %s)) return 0;", name, a, b);
        return true;
    }
    if (!TypeOperator(type, "=="))
        return false;
    __CCCC_PUT(g, "if (!(%s == %s)) return 0;", a, b);
    return true;
}

[[cccc::comptime]]
void __cccc_equals_enter(struct __cccc_derive *g, const char *a, const char *b,
                         const char *na, const char *nb) {
    if (na)
        __CCCC_PUT(g, "if (%s != %s) return 0;", na, nb);
    __CCCC_PUT(g, "if (%s != %s) { if (!%s || !%s) return 0;", a, b, a, b);
}

[[cccc::comptime]]
void __cccc_close_brace(struct __cccc_derive *g, const char *na,
                        const char *nb) {
    __cccc_put(g, "}");
}

[[cccc::comptime(attribute("equals"))]] void
__cccc_equals(AttrTarget *target) {
    struct __cccc_derive g = {.mark   = "equals",
                              .skip   = "equals_skip",
                              .scalar = __cccc_equals_scalar,
                              .string = __cccc_equals_string,
                              .own    = __cccc_equals_own,
                              .enter  = __cccc_equals_enter,
                              .leave  = __cccc_close_brace};
    __cccc_derive_begin(&g, target, GetType("_Bool"), 0, false, "==");
    __cccc_derive_end(&g, target, "", "return 1;");
}

[[cccc::comptime]]
void __cccc_hash_scalar(struct __cccc_derive *g, Type *type, const char *a,
                        const char *b, const char *name) {
    int kind = TypeKind(type);
    if (kind == TK_COMPLEX)
        for (int part = 0; part < 2; part++)
            __CCCC_PUT(g, "h = __cccc_hash_double(h, (double)%s);",
                       __cccc_complex_part(type, a, part));
    else if (__cccc_is_real(type))
        __CCCC_PUT(g, "h = __cccc_hash_double(h, (double)%s);", a);
    else if (kind == TK_BITINT)
        for (int bit = 0; bit < TypeSize(type) * 8; bit += 64)
            __CCCC_PUT(g,
                       "h = __cccc_hash_int(h, (unsigned long long)(%s >> %d));",
                       a, bit);
    else
        __CCCC_PUT(g, "h = __cccc_hash_int(h, (unsigned long long)%s);", a);
}

[[cccc::comptime]]
void __cccc_hash_string(struct __cccc_derive *g, const char *a, const char *b,
                        const char *count, bool all) {
    __CCCC_PUT(g, "h = __cccc_hash_text(h, %s, %s, %d);", a,
               count ? count : "-1", all);
}

[[cccc::comptime]]
bool __cccc_hash_own(struct __cccc_derive *g, Type *type, const char *a,
                     const char *b, const char *name) {
    if (TypeSize(type) < 0) {
        __CCCC_PUT(g, "h = __cccc_hash_int(h, %s(%s));", name, a);
        return true;
    }
    Obj *own = TypeMethod(type, "hash");
    if (own && TypeParamCount(ObjType(own)) == 1) {
        __CCCC_PUT(g, "h = __cccc_hash_int(h, (unsigned long long)%s.hash());",
                   a);
        return true;
    }
    Obj *equals = TypeOperator(type, "==");
    if (equals)
        MacroErrorAt(g->site,
                     "@hash: '%s' is a '%s', which has its own '==' (%s) but no "
                     "method 'hash' to match it",
                     name, TypeName(type), ObjName(equals));
    return false;
}

[[cccc::comptime]]
void __cccc_hash_enter(struct __cccc_derive *g, const char *a, const char *b,
                       const char *na, const char *nb) {
    if (na)
        __CCCC_PUT(g, "h = __cccc_hash_int(h, (unsigned long long)%s);", na);
    __CCCC_PUT(g, "h = __cccc_hash_int(h, %s != 0); if (%s) {", a, a);
}

[[cccc::comptime(attribute("hash"))]] void
__cccc_hash(AttrTarget *target) {
    struct __cccc_derive g = {.mark   = "hash",
                              .skip   = "equals_skip",
                              .scalar = __cccc_hash_scalar,
                              .string = __cccc_hash_string,
                              .own    = __cccc_hash_own,
                              .enter  = __cccc_hash_enter,
                              .leave  = __cccc_close_brace};
    __cccc_derive_begin(&g, target, GetType("unsigned long long"), 0, true, 0);
    __cccc_derive_end(&g, target,
                      "unsigned long long h = 14695981039346656037ull;",
                      "return h;");
}

[[cccc::comptime(attribute("hashable"))]] void
__cccc_hashable(AttrTarget *target) {
    __cccc_equals(target);
    __cccc_hash(target);
}

#endif // __CCCC_DERIVE_EQUALITY_H
