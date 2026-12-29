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
 * @file derive/write.h
 * @brief What the generators that write text share: the output, and values that
 * `@dump`, `@to_string` and `@to_json` write alike.
 */

#ifndef __CCCC_DERIVE_WRITE_H
#define __CCCC_DERIVE_WRITE_H

#include <cccc/derive/common.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __CCCC__
#pragma cccc comptime
#endif

#pragma cccc emit begin
// A file, or `size` bytes at `text`. `length` counts all that was written.
typedef struct {
    FILE  *file;
    char  *text;
    size_t size, length;
} __cccc_out;

[[gnu::weak]]
void __cccc_put_bytes(__cccc_out *o, const char *s, size_t count) {
    if (o->file)
        fwrite(s, 1, count, o->file);
    else
        for (size_t i = 0; i < count && o->length + i + 1 < o->size; i++)
            o->text[o->length + i] = s[i];
    o->length += count;
}

[[gnu::weak]]
void __cccc_put_text(__cccc_out *o, const char *s) {
    __cccc_put_bytes(o, s, strlen(s));
}

// Ends the text, and returns the length all of it needs.
[[gnu::weak]]
size_t __cccc_put_end(__cccc_out *o) {
    if (o->size)
        o->text[o->length < o->size ? o->length : o->size - 1] = 0;
    return o->length;
}

[[gnu::weak]]
void __cccc_put_signed(__cccc_out *o, long long v) {
    char s[24];
    snprintf(s, sizeof s, "%lld", v);
    __cccc_put_text(o, s);
}

[[gnu::weak]]
void __cccc_put_unsigned(__cccc_out *o, unsigned long long v) {
    char s[24];
    snprintf(s, sizeof s, "%llu", v);
    __cccc_put_text(o, s);
}

// Reads all `count` bytes at `s`, a number with a '.' in any locale, as a float
// or double of `size` bytes, or a long double. Returns 0 on success, -1 without
// memory.
[[gnu::weak]]
int __cccc_real_value(const char *s, size_t count, int size, long double *v) {
    static const char *const points[] = {".", ",", "\xd9\xab"};
    char  small[64];
    char *text = count + 2 < sizeof small ? small : malloc(count + 3);
    if (!text)
        return -1;
    int failed = 1;
    for (int i = 0; failed && i < 3; i++) {
        size_t length = 0;
        for (size_t k = 0; k < count; k++)
            if (s[k] != '.')
                text[length++] = s[k];
            else
                for (const char *p = points[i]; *p; p++)
                    text[length++] = *p;
        text[length] = 0;
        char *end;
        *v = size == 4   ? strtof(text, &end)
             : size == 8 ? strtod(text, &end)
                         : strtold(text, &end);
        failed = end != text + length;
    }
    if (text != small)
        free(text);
    return failed;
}

// The fewest digits that read back as the same value of `size` bytes.
[[gnu::weak]]
void __cccc_put_real(__cccc_out *o, long double v, int size) {
    if (v != v || v - v != 0) {
        __cccc_put_text(o, v != v ? "nan" : v < 0 ? "-inf" : "inf");
        return;
    }
    char s[64];
    for (int digits = size == 2 ? 5 : size == 4 ? 6 : 15;; digits++) {
        snprintf(s, sizeof s, "%.*Lg", digits, v);
        size_t length = 0;
        for (size_t i = 0; s[i]; i++) {
            if (strchr("0123456789+-e", s[i]))
                s[length++] = s[i];
            else if (s[length - 1] != '.')
                s[length++] = '.';
        }
        s[length] = 0;
        long double back;
        if (size == 2 || digits >= 36 ||
            (!__cccc_real_value(s, length, size, &back) && back == v))
            break;
    }
    __cccc_put_text(o, s);
}

[[gnu::weak]]
void __cccc_put_complex(__cccc_out *o, long double r, long double i, int size) {
    __cccc_put_real(o, r, size);
    if (!__builtin_signbit(i) || i != i)
        __cccc_put_text(o, "+");
    __cccc_put_real(o, i, size);
    __cccc_put_text(o, "i");
}

// `s` in quotes: `count` chars, or without `all` up to a zero before that. A
// negative count without `all` is no limit.
[[gnu::weak]]
void __cccc_put_string(__cccc_out *o, const char *s, long long count, bool all,
                       bool json) {
    static const char names[]      = "\"\"\\\\\nn\tt\rr\bb\ff";
    long long         start        = 0, i;
    __cccc_put_text(o, "\"");
    for (i = 0; (i < count || (!all && count < 0)) && (all || s[i]); i++) {
        unsigned char u = (unsigned char)s[i];
        if (u >= 32 && u != '"' && u != '\\' && (json || u != 127))
            continue;
        char escape[8] = {'\\'};
        for (int k = 0; k < (json ? 14 : 10); k += 2)
            if (s[i] == names[k])
                escape[1] = names[k + 1];
        if (!escape[1])
            snprintf(escape, sizeof escape, json ? "\\u%04x" : "\\%03o", u);
        __cccc_put_bytes(o, s + start, (size_t)(i - start));
        __cccc_put_text(o, escape);
        start = i + 1;
    }
    __cccc_put_bytes(o, s + start, (size_t)(i - start));
    __cccc_put_text(o, "\"");
}
#pragma cccc emit end

// `text` as it is written in a string literal.
[[cccc::comptime]]
char *__cccc_literal(const char *text) {
    char *out = malloc(strlen(text) * 4 + 1), *to = out;
    for (; *text; text++) {
        unsigned char u = (unsigned char)*text;
        if (u < 32 || u > 126 || u == '"' || u == '\\')
            to += snprintf(to, 5, "\\%03o", u);
        else
            *to++ = (char)u;
    }
    *to = 0;
    return out;
}

[[cccc::comptime]]
void __cccc_write_text(struct __cccc_derive *g, const char *text) {
    __CCCC_PUT(g, "__cccc_put_text(&o, \"%s\");", __cccc_literal(text));
}

[[cccc::comptime]]
void __cccc_write_integer(struct __cccc_derive *g, Type *type, const char *a) {
    if (TypeSize(type) > 8) {
        int room = TypeSize(type) * 8 / 3 + 3;
        __CCCC_PUT(g, "{ __typeof__(+%s) v = %s; char d[%d]; int k = %d;"
                      "  int below = v < 0; d[k] = 0;"
                      "  do { int m = (int)(v %% 10);"
                      "       d[--k] = (char)('0' + (m < 0 ? -m : m)); v /= 10;"
                      "  } while (v); if (below) d[--k] = '-';"
                      "  __cccc_put_text(&o, d + k); }",
                   a, a, room, room - 1);
    } else if (TypeIsUnsigned(type)) {
        __CCCC_PUT(g, "__cccc_put_unsigned(&o, (unsigned long long)%s);", a);
    } else {
        __CCCC_PUT(g, "__cccc_put_signed(&o, (long long)%s);", a);
    }
}

// Writes the names of the bits in `v`, an unsigned long long, as `R|W`, those that
// stand for the most bits first. Bits without a name are written after them with
// `rest`; otherwise they make it a number.
[[cccc::comptime]]
void __cccc_write_flags(struct __cccc_derive *g, Type *type, const char *quote,
                        bool rest) {
    int                count = EnumValueCount(type), sorted = 0;
    unsigned long long named = 0;
    int               *order = malloc((size_t)(count + 1) * sizeof *order);
    const char        *zero  = 0;
    for (int i = 0; i < count; i++) {
        named |= (unsigned long long)EnumValue(type, i);
        if (!EnumValue(type, i) && !zero)
            zero = EnumValueName(type, i);
    }
    for (int bits = 64; bits; bits--)
        for (int i = 0; i < count; i++) {
            bool seen = false;
            for (int j = 0; j < i; j++)
                seen |= EnumValue(type, j) == EnumValue(type, i);
            if (!seen && __builtin_popcountll(
                             (unsigned long long)EnumValue(type, i)) == bits)
                order[sorted++] = i;
        }
    if (zero)
        __CCCC_PUT(g, "if (!v) __cccc_put_text(&o, \"%s%s%s\"); else ", quote, zero,
                   quote);
    __CCCC_PUT(g, "if (!v%s) __cccc_put_unsigned(&o, v); else {"
                  "  const char *between = \"%s\";",
               rest ? "" : __cccc_format(" || v & ~%lluull", named), quote);
    for (int i = 0; i < sorted; i++) {
        const char *value = __cccc_whole(EnumValue(type, order[i]), true);
        __CCCC_PUT(g, "if ((v & %s) == %s) { __cccc_put_text(&o, between);"
                      "  __cccc_put_text(&o, \"%s\"); between = \"|\"; v &= ~%s; }",
                   value, value, EnumValueName(type, order[i]), value);
    }
    if (rest)
        __cccc_put(g, "if (v) { char s[24]; snprintf(s, sizeof s, \"%s0x%llx\","
                      " between, v); __cccc_put_text(&o, s); }");
    __CCCC_PUT(g, "__cccc_put_text(&o, \"%s\"); }", quote);
}

[[cccc::comptime]]
void __cccc_write_scalar(struct __cccc_derive *g, Type *type, const char *a,
                         const char *b, const char *name) {
    int         kind  = TypeKind(type);
    const char *quote = g->json ? "\\\"" : "";
    if (kind == TK_ENUM && __cccc_flag_enum(type, false)) {
        __CCCC_PUT(g, "{ unsigned long long v = (unsigned long long)%s;", a);
        __cccc_write_flags(g, type, quote, false);
        __cccc_put(g, "}");
    } else if (kind == TK_ENUM && EnumValueCount(type)) {
        const char *as =
            TypeIsUnsigned(type) ? "unsigned long long" : "long long";
        __CCCC_PUT(g, "{ %s v = (%s)%s;", as, as, a);
        for (int i = 0; i < EnumValueCount(type); i++)
            __CCCC_PUT(g, "if (v == %s) __cccc_put_text(&o, \"%s%s%s\"); else ",
                       __cccc_enum_value(type, i), quote, EnumValueName(type, i),
                       quote);
        __cccc_write_integer(g, type, "v");
        __cccc_put(g, "}");
    } else if (kind == TK_BOOL) {
        __CCCC_PUT(g, "__cccc_put_text(&o, %s ? \"true\" : \"false\");", a);
    } else if (__cccc_is_real(type)) {
        if (g->json)
            __CCCC_PUT(g, "if (%s - %s != 0) __cccc_put_text(&o, \"null\"); else ",
                       a, a);
        __CCCC_PUT(g, "__cccc_put_real(&o, %s, %d);", a, TypeSize(type));
    } else if (kind == TK_PTR || kind == TK_BLOCK) {
        if (g->json)
            __cccc_unsupported(g, name, kind == TK_PTR
                                            ? "is a pointer without @owned or "
                                              "@content"
                                            : "is a block");
        __CCCC_PUT(g, "if (%s) { char s[32];"
                      "  snprintf(s, sizeof s, \"%%p\", (void *)%s);"
                      "  __cccc_put_text(&o, s);"
                      "} else __cccc_put_text(&o, \"NULL\");",
                   a, a);
    } else if (kind == TK_COMPLEX) {
        if (g->json)
            __cccc_unsupported(g, name, "is _Complex");
        int size = TypeSize(type) / 2;
        __CCCC_PUT(g, "__cccc_put_complex(&o, %s, %s, %d);",
                   __cccc_complex_part(type, a, 0),
                   __cccc_complex_part(type, a, 1), size);
    } else {
        if (g->json && TypeSize(type) > 8)
            __cccc_unsupported(g, name, "is an integer of more than 64 bits");
        __cccc_write_integer(g, type, a);
    }
}

[[cccc::comptime]]
void __cccc_write_string(struct __cccc_derive *g, const char *a, const char *b,
                         const char *count, bool all) {
    __CCCC_PUT(g, "__cccc_put_string(&o, %s, %s, %s, %s);", a,
               count ? count : "-1", all ? "true" : "false",
               g->json ? "true" : "false");
}

[[cccc::comptime]]
bool __cccc_write_own(struct __cccc_derive *g, Type *type, const char *a,
                      const char *b, const char *name) {
    bool  to_file = !g->third;
    char *call    = __cccc_format("%s(%s", name, a);
    if (TypeSize(type) >= 0) {
        Obj *own  = TypeMethod(type, g->mark);
        Obj *pair = TypeMethodSoFar(type, g->pair);
        if (!pair && !own)
            pair = TypeStaticMethod(type, g->pair);
        if (own && (TypeParamCount(ObjType(own)) != (to_file ? 2 : 3) ||
                    !TypeSame(TypeParamAt(ObjType(own), 1),
                              TypeParamAt(ObjType(g->fn), 1)))) {
            if (to_file)
                return false;
            MacroErrorAt(g->site,
                         "@%s: '%s' is a '%s', whose own '%s' has to be size_t "
                         "%s(const %s *, char *, size_t)",
                         g->mark, name, TypeName(type), g->mark, ObjName(own),
                         TypeName(type));
        }
        if (!__cccc_has_own(g, type, own, pair, name))
            return false;
        call = __cccc_format("%s.%s(", a, g->mark);
    } else {
        call = __cccc_format("%s, ", call);
    }
    if (to_file)
        __CCCC_PUT(g, "%so.file);", call);
    else
        __CCCC_PUT(g, "{ size_t at = o.length < o.size ? o.length : o.size;"
                      "  o.length += %so.size ? o.text + at : 0, o.size - at); }",
                   call);
    return true;
}

[[cccc::comptime]]
void __cccc_write_enter(struct __cccc_derive *g, const char *a, const char *b,
                        const char *na, const char *nb) {
    __CCCC_PUT(g, "if (!%s) __cccc_put_text(&o, \"%s\"); else {", a,
               g->json ? "null" : "NULL");
}

[[cccc::comptime]]
void __cccc_write_leave(struct __cccc_derive *g, const char *na,
                        const char *nb) {
    __cccc_put(g, "}");
}

// `size_t T_<mark>(const T *a, char *b, size_t c)`, or with a file
// `void T_<mark>(const T *a, FILE *b)`.
[[cccc::comptime]]
void __cccc_write_function(struct __cccc_derive *g, AttrTarget *target,
                           bool to_file) {
    g->scalar = __cccc_write_scalar;
    g->string = __cccc_write_string;
    g->own    = __cccc_write_own;
    g->enter  = __cccc_write_enter;
    g->leave  = __cccc_write_leave;
    if (!to_file)
        g->third = GetType("size_t");
    __cccc_derive_begin(g, target, GetType(to_file ? "void" : "size_t"),
                        MakePointer(GetType(to_file ? "FILE" : "char")), false,
                        0);
    __cccc_derive_end(g, target,
                      to_file ? "__cccc_out o = {.file = $2};"
                              : "__cccc_out o = {.text = $2, .size = $3};",
                      to_file ? "" : "return __cccc_put_end(&o);");
}

#endif // __CCCC_DERIVE_WRITE_H
