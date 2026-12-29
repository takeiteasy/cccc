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
 * @file derive/read.h
 * @brief What `@from_string` and `@from_json` share: the text being read, and
 * filling in a struct from it.
 */

#ifndef __CCCC_DERIVE_READ_H
#define __CCCC_DERIVE_READ_H

#include <cccc/derive/lifecycle.h>
#include <cccc/derive/write.h>
#ifdef __CCCC__
#pragma cccc comptime
#endif

#pragma cccc emit begin
// The text being read. Every function that returns int gives 0 on success, and
// otherwise leaves `at` where the mistake is.
typedef struct {
    const char *start, *at, *token; // `token` is the last number
    int         depth;
    bool        json, no_memory;
} __cccc_in;

// A quoted JSON string without its quotes, or a word.
typedef struct {
    const char *begin, *at, *end;
} __cccc_key;

[[gnu::weak]]
void __cccc_in_space(__cccc_in *in) {
    while (*in->at == ' ' || *in->at == '\t' || *in->at == '\n' ||
           *in->at == '\r')
        in->at++;
}

[[gnu::weak]]
int __cccc_in_no_memory(__cccc_in *in) {
    in->no_memory = true;
    return 1;
}

// Back to the number just read, which does not fit.
[[gnu::weak]]
int __cccc_in_unfit(__cccc_in *in) {
    in->at = in->token;
    return 1;
}

[[gnu::weak]]
bool __cccc_in_word_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '$' ||
           (unsigned char)c > 127;
}

// Goes into a struct, '{', or a list.
[[gnu::weak]]
int __cccc_in_open(__cccc_in *in, bool list) {
    __cccc_in_space(in);
    // The name of the type.
    if (!in->json && !list)
        while (__cccc_in_word_char(*in->at) || *in->at == ' ')
            in->at++;
    if (*in->at != (in->json && list ? '[' : '{') || in->depth == 1000)
        return 1;
    in->depth++;
    in->at++;
    return 0;
}

// 1 before another member or element, 0 after the last one, -1 for a mistake.
[[gnu::weak]]
int __cccc_in_more(__cccc_in *in, bool list, bool *first) {
    __cccc_in_space(in);
    if (*in->at == (in->json && list ? ']' : '}')) {
        in->at++;
        in->depth--;
        return 0;
    }
    if (!*first) {
        if (*in->at != ',')
            return -1;
        in->at++;
        __cccc_in_space(in);
    }
    *first = false;
    return 1;
}

[[gnu::weak]]
int __cccc_in_hex(const char *s, unsigned *v) {
    *v = 0;
    for (int i = 0; i < 4; i++) {
        char c     = s[i];
        int  digit = c >= '0' && c <= '9'   ? c - '0'
                     : c >= 'a' && c <= 'f' ? c - 'a' + 10
                     : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                            : -1;
        if (digit < 0)
            return 1;
        *v = *v * 16 + (unsigned)digit;
    }
    return 0;
}

// Decodes one character of a string at `*at` into `out`. Returns its length in
// bytes, or -1 with `*at` left at it.
[[gnu::weak]]
int __cccc_in_char(bool json, const char **at, char out[4]) {
    static const char names[] = "\"\"\\\\n\nt\tr\r//b\bf\f";
    const char       *p       = *at;
    out[0]                    = *p;
    if ((unsigned char)*p < 32)
        return -1;
    if (*p != '\\') {
        *at = p + 1;
        return 1;
    }
    p++;
    for (int i = 0; i < (json ? 16 : 10); i += 2)
        if (*p == names[i]) {
            out[0] = names[i + 1];
            *at    = p + 1;
            return 1;
        }
    if (!json) {
        unsigned v = 0;
        for (int i = 0; i < 3; i++, p++) {
            if (*p < '0' || *p > '7')
                return -1;
            v = v * 8 + (unsigned)(*p - '0');
        }
        if (v > 255)
            return -1;
        out[0] = (char)v;
        *at    = p;
        return 1;
    }
    unsigned v, low;
    if (*p != 'u' || __cccc_in_hex(p + 1, &v))
        return -1;
    p += 5;
    if (v >= 0xdc00 && v < 0xe000)
        return -1;
    if (v >= 0xd800 && v < 0xdc00) {
        if (p[0] != '\\' || p[1] != 'u' || __cccc_in_hex(p + 2, &low) ||
            low < 0xdc00 || low >= 0xe000)
            return -1;
        v = 0x10000 + ((v - 0xd800) << 10) + (low - 0xdc00);
        p += 6;
    }
    *at = p;
    if (v < 0x80) {
        out[0] = (char)v;
        return 1;
    }
    int length = v < 0x800 ? 2 : v < 0x10000 ? 3 : 4;
    for (int i = length - 1; i > 0; i--, v >>= 6)
        out[i] = (char)(0x80 | (v & 0x3f));
    out[0] = (char)((0xf00 >> length & 0xff) | v);
    return length;
}

// Reads a string into the `size` bytes at `out`, or only measures it when that is
// NULL. A zero in it is a mistake unless `zeros`.
[[gnu::weak]]
int __cccc_in_string(__cccc_in *in, char *out, long long size,
                     long long *length, bool zeros) {
    __cccc_in_space(in);
    if (*in->at != '"')
        return 1;
    const char *p = in->at + 1;
    long long   n = 0;
    while (*p != '"') {
        char        c[4];
        const char *here  = p;
        int         bytes = __cccc_in_char(in->json, &p, c);
        if (bytes < 0 || (!c[0] && !zeros) || (out && size - n < bytes)) {
            in->at = here;
            return 1;
        }
        for (int i = 0; i < bytes; i++, n++)
            if (out)
                out[n] = c[i];
    }
    if (length)
        *length = n;
    if (out)
        in->at = p + 1;
    return 0;
}

// Reads a string into new memory, stored in the pointer at `to`.
[[gnu::weak]]
int __cccc_in_new_string(__cccc_in *in, void *to, long long *length) {
    long long n;
    if (__cccc_in_string(in, 0, 0, &n, length != 0))
        return 1;
    char *text = malloc((size_t)n + 1);
    if (!text)
        return __cccc_in_no_memory(in);
    text[n] = 0;
    memcpy(to, &text, sizeof text);
    return __cccc_in_string(in, text, n, length, length != 0);
}

[[gnu::weak]]
int __cccc_in_key(__cccc_in *in, __cccc_key *key) {
    __cccc_in_space(in);
    key->begin = key->at = in->at;
    if (in->json) {
        if (*in->at != '"')
            return 1;
        key->at = ++in->at;
        while (*in->at != '"') {
            char c[4];
            if (__cccc_in_char(true, &in->at, c) < 0)
                return 1;
        }
        key->end = in->at++;
        return 0;
    }
    while (__cccc_in_word_char(*in->at))
        in->at++;
    key->end = in->at;
    return key->end == key->at;
}

// The name of a member, and what follows it.
[[gnu::weak]]
int __cccc_in_name(__cccc_in *in, __cccc_key *key) {
    if (__cccc_in_key(in, key))
        return 1;
    __cccc_in_space(in);
    if (*in->at != (in->json ? ':' : '='))
        return 1;
    in->at++;
    return 0;
}

[[gnu::weak]]
bool __cccc_key_is(const __cccc_in *in, const __cccc_key *key,
                   const char *name) {
    for (const char *p = key->at; p < key->end;) {
        char c[4];
        int  bytes = 1;
        if (in->json)
            bytes = __cccc_in_char(true, &p, c);
        else
            c[0] = *p++;
        for (int i = 0; i < bytes; i++, name++)
            if (!*name || *name != c[i])
                return false;
    }
    return !*name;
}

// Steps over `word` if it is next.
[[gnu::weak]]
bool __cccc_in_is(__cccc_in *in, const char *word) {
    __cccc_in_space(in);
    size_t length = strlen(word);
    if (strncmp(in->at, word, length) || __cccc_in_word_char(in->at[length]))
        return false;
    in->at += length;
    return true;
}

[[gnu::weak]]
bool __cccc_in_null(__cccc_in *in) {
    return __cccc_in_is(in, in->json ? "null" : "NULL");
}

[[gnu::weak]]
int __cccc_in_bool(__cccc_in *in, bool *v) {
    *v = __cccc_in_is(in, "true");
    return !*v && !__cccc_in_is(in, "false");
}

[[gnu::weak]]
bool __cccc_in_digits(__cccc_in *in) {
    __cccc_in_space(in);
    return *in->at == '-' || (*in->at >= '0' && *in->at <= '9');
}

// The end of the number at `p`, or NULL.
[[gnu::weak]]
const char *__cccc_number_end(const char *p, bool whole) {
    if (*p == '-')
        p++;
    const char *digits = p;
    while (*p >= '0' && *p <= '9')
        p++;
    if (p == digits || (*digits == '0' && p > digits + 1))
        return 0;
    if (whole)
        return *p == '.' || *p == 'e' || *p == 'E' ? 0 : p;
    if (*p == '.') {
        digits = ++p;
        while (*p >= '0' && *p <= '9')
            p++;
        if (p == digits)
            return 0;
    }
    if (*p == 'e' || *p == 'E') {
        p++;
        if (*p == '+' || *p == '-')
            p++;
        digits = p;
        while (*p >= '0' && *p <= '9')
            p++;
        if (p == digits)
            return 0;
    }
    return p;
}

[[gnu::weak]]
int __cccc_in_whole(__cccc_in *in, bool *below, unsigned long long *v) {
    __cccc_in_space(in);
    const char *p   = in->at;
    const char *end = __cccc_number_end(p, true);
    if (!end)
        return 1;
    *below = *p == '-';
    *v     = 0;
    for (p += *below; p < end; p++) {
        unsigned digit = (unsigned)(*p - '0');
        if (*v > (~0ull - digit) / 10)
            return 1;
        *v = *v * 10 + digit;
    }
    in->token = in->at;
    in->at    = end;
    return 0;
}

[[gnu::weak]]
int __cccc_in_signed(__cccc_in *in, long long *v) {
    bool               below;
    unsigned long long size;
    if (__cccc_in_whole(in, &below, &size))
        return 1;
    if (size > 9223372036854775807ull + below)
        return __cccc_in_unfit(in);
    *v = below && size ? -(long long)(size - 1) - 1 : (long long)size;
    return 0;
}

[[gnu::weak]]
int __cccc_in_unsigned(__cccc_in *in, unsigned long long *v) {
    bool below;
    if (__cccc_in_whole(in, &below, v))
        return 1;
    return below && *v ? __cccc_in_unfit(in) : 0;
}

// Reads a float or double of `size` bytes, or a long double, into `to`.
[[gnu::weak]]
int __cccc_in_real(__cccc_in *in, int size, void *to) {
    __cccc_in_space(in);
    in->token     = in->at;
    long double v = 0;
    if (in->json ? __cccc_in_null(in)
                 : __cccc_in_is(in, "nan") || __cccc_in_is(in, "-nan")) {
        v = __builtin_nan("");
    } else if (!in->json && __cccc_in_is(in, "inf")) {
        v = __builtin_inf();
    } else if (!in->json && __cccc_in_is(in, "-inf")) {
        v = -__builtin_inf();
    } else {
        const char *end = __cccc_number_end(in->at, false);
        if (!end)
            return 1;
        int failed = __cccc_real_value(in->at, (size_t)(end - in->at), size, &v);
        if (failed)
            return failed < 0 ? __cccc_in_no_memory(in) : 1;
        if (v - v != 0)
            return 1;
        in->at = end;
    }
    float  f = (float)v;
    double d = (double)v;
    memcpy(to, size == 4 ? (void *)&f : size == 8 ? (void *)&d : (void *)&v,
           (size_t)size);
    return 0;
}

// `1.5-2i`, whose parts are of `size` bytes.
[[gnu::weak]]
int __cccc_in_complex(__cccc_in *in, int size, void *to) {
    if (__cccc_in_real(in, size, to))
        return 1;
    if (*in->at == '+')
        in->at++;
    else if (*in->at != '-')
        return 1;
    // "infi" and "nani" are the words with the unit.
    const char *p = in->at + (*in->at == '-');
    if (!strncmp(p, "infi", 4) || !strncmp(p, "nani", 4)) {
        long double v = *p == 'n' ? __builtin_nan("") : __builtin_inf();
        v             = p == in->at ? v : -v;
        float  f      = (float)v;
        double d      = (double)v;
        memcpy((char *)to + size,
               size == 4   ? (void *)&f
               : size == 8 ? (void *)&d
                           : (void *)&v,
               (size_t)size);
        in->at = p + 3;
    } else if (__cccc_in_real(in, size, (char *)to + size)) {
        return 1;
    }
    if (*in->at != 'i')
        return 1;
    in->at++;
    return 0;
}

// Steps over any value.
[[gnu::weak]]
int __cccc_in_skip(__cccc_in *in) {
    __cccc_in_space(in);
    __cccc_key key;
    if (!in->json) {
        // Up to the ',' or '}' after it.
        for (int level = 0;; in->at++) {
            char c = *in->at;
            if (!c)
                return 1;
            if (!level && (c == ',' || c == '}'))
                return 0;
            level += (c == '{') - (c == '}');
            for (bool quoted = c == '"'; quoted;) {
                in->at++;
                if (*in->at == '\\' && in->at[1])
                    in->at++;
                else if (!*in->at)
                    return 1;
                else
                    quoted = *in->at != '"';
            }
        }
    }
    if (*in->at == '"')
        return __cccc_in_key(in, &key);
    if (*in->at == '{' || *in->at == '[') {
        bool list = *in->at == '[', first = true;
        int  more;
        if (__cccc_in_open(in, list))
            return 1;
        while ((more = __cccc_in_more(in, list, &first)) > 0)
            if ((!list && __cccc_in_name(in, &key)) || __cccc_in_skip(in))
                return 1;
        return more < 0;
    }
    bool v;
    if (__cccc_in_null(in) || !__cccc_in_bool(in, &v))
        return 0;
    const char *end = __cccc_number_end(in->at, false);
    if (!end)
        return 1;
    in->at = end;
    return 0;
}

// Copies the text of the next value to `*copy`, for a function that reads only
// that. `token` is its start.
[[gnu::weak]]
int __cccc_in_part(__cccc_in *in, char **copy) {
    __cccc_in_space(in);
    const char *begin = in->at;
    if (__cccc_in_skip(in))
        return 1;
    size_t length = (size_t)(in->at - begin);
    in->token     = begin;
    *copy         = malloc(length + 1);
    if (!*copy)
        return __cccc_in_no_memory(in);
    memcpy(*copy, begin, length);
    (*copy)[length] = 0;
    return 0;
}

// What that function returned.
[[gnu::weak]]
int __cccc_in_part_done(__cccc_in *in, long result) {
    if (result < 0)
        return __cccc_in_no_memory(in);
    if (result > in->at - in->token)
        result = (long)(in->at - in->token) + 1;
    if (result)
        in->at = in->token + result - 1;
    return result != 0;
}

// Makes room for twice as many elements of `size` bytes, which are zero, at the
// pointer `to`.
[[gnu::weak]]
int __cccc_in_grow(__cccc_in *in, void *to, long long *room, size_t size) {
    long long more = *room ? *room * 2 : 4;
    char     *p;
    memcpy(&p, to, sizeof p);
    p = realloc(p, (size_t)more * size);
    if (!p)
        return __cccc_in_no_memory(in);
    memset(p + (size_t)*room * size, 0, (size_t)(more - *room) * size);
    memcpy(to, &p, sizeof p);
    *room = more;
    return 0;
}

// Stores a new zeroed value of `size` bytes in the pointer at `to`.
[[gnu::weak]]
int __cccc_in_new(__cccc_in *in, void *to, size_t size) {
    void *p = calloc(1, size ? size : 1);
    if (!p)
        return __cccc_in_no_memory(in);
    memcpy(to, &p, sizeof p);
    return 0;
}
#pragma cccc emit end

// The parameters of the function being written: $1 is the `__cccc_in *`, $2 the
// struct. A statement that fails returns 1; the caller frees what there is.

[[cccc::comptime]]
void __cccc_read_struct(struct __cccc_derive *g, Type *type, const char *in,
                        const char *name);

[[cccc::comptime]]
void __cccc_read_value(struct __cccc_derive *g, Type *type, const char *to,
                       const char *name, bool bits);

// The key of a member in the text.
[[cccc::comptime]]
const char *__cccc_key_of(struct __cccc_derive *g, Member *m) {
    if (g->json && MemberHasAttr(m, "json_name"))
        return StringLiteralValue(MemberAttrArg(m, "json_name", 0));
    return MemberName(m);
}

// A name for a function of struct `type` that only generated code calls.
[[cccc::comptime]]
char *__cccc_read_name(struct __cccc_derive *g, const char *type_name,
                       const char *what) {
    return __cccc_format("__cccc_%s_%s_%s", type_name, what,
                         g->json ? "json" : "string");
}

// A cast to the type of `to`, for a value whose range is checked after it.
[[cccc::comptime]]
char *__cccc_cast_like(const char *to, bool bits) {
    return __cccc_format("(__typeof__(%s%s))", to, bits ? " + 0" : "");
}

[[cccc::comptime]]
void __cccc_read_integer(struct __cccc_derive *g, Type *type, const char *to,
                         bool bits) {
    char *cast = __cccc_cast_like(to, bits);
    bool        without = TypeIsUnsigned(type);
    const char *kind    = without ? "unsigned" : "signed";
    if (TypeSize(type) <= 8) {
        __CCCC_PUT(g, "{ %s long long v; if (__cccc_in_%s($1, &v)) return 1;"
                      "  %s = %sv; if ((%s long long)%s != v)"
                      "    return __cccc_in_unfit($1); }",
                   kind, kind, to, cast, kind, to);
        return;
    }
    int width = TypeBitWidth(type);
    char *wide = width == 128 ? "unsigned __int128"
                              : __cccc_format("unsigned _BitInt(%d)", width);
    __CCCC_PUT(g, "{ %s v = 0, most = (%s)-1; most = most %s;"
                  "  __cccc_in_space($1);"
                  "  const char *p = $1->at, *end = __cccc_number_end(p, true);"
                  "  if (!end) return 1;"
                  "  bool below = *p == '-'; p += below;"
                  "  if (below) most = %s;"
                  "  for (; p < end; p++) {"
                  "    unsigned digit = (unsigned)(*p - '0');"
                  "    if (digit > most || v > (most - digit) / 10) return 1;"
                  "    v = v * 10 + digit; }"
                  "  $1->at = end; %s = %s(below ? (%s)-v : v); }",
               wide, wide, without ? "" : "/ 2",
               without ? "0" : "most + 1", to, cast, wide);
}

[[cccc::comptime]]
void __cccc_read_enum(struct __cccc_derive *g, Type *type, const char *to,
                      bool bits) {
    __cccc_put(g, "if (__cccc_in_digits($1)) ");
    __cccc_read_integer(g, type, to, bits);
    __cccc_put(g, "else { __cccc_key word; bool found = false;"
                  "  if (__cccc_in_key($1, &word)) return 1;");
    for (int i = 0; i < EnumValueCount(type); i++) {
        char *value = __cccc_enum_value(type, i);
        char *fits  = bits ? __cccc_format("(long long)%s == (long long)%s", to,
                                           value)
                           : "true";
        __CCCC_PUT(g, "if (!found && __cccc_key_is($1, &word, \"%s\"))"
                      "  { %s = %s; found = %s; }",
                   __cccc_literal(EnumValueName(type, i)), to, value, fits);
    }
    __cccc_put(g, "if (!found) { $1->at = word.begin; return 1; } }");
}

// Reads struct `type` with its own function, if it has one.
[[cccc::comptime]]
bool __cccc_read_own(struct __cccc_derive *g, Type *type, const char *to,
                     const char *name) {
    Obj *own  = TypeStaticMethod(type, g->mark);
    Obj *pair = TypeMethodSoFar(type, g->pair);
    if (!__cccc_has_own(g, type, own, pair, name))
        return false;
    Obj *inner = TypeStaticMethod(type, __cccc_format("__cccc_%s", g->mark));
    if (inner) {
        __CCCC_PUT(g, "if (%s($1, &%s)) return 1;", ObjName(inner), to);
        return true;
    }
    Type *fn = ObjType(own);
    if (TypeParamCount(fn) != 2 ||
        !TypeSame(TypeParamAt(fn, 0), MakePointer(MakeConst(GetType("char")))) ||
        !TypeSame(TypeParamAt(fn, 1), MakePointer(type)) ||
        TypeKind(TypeReturnType(fn)) == TK_VOID)
        __CCCC_ERROR(g, "'%s' is a '%s', whose own '%s' has to be long %s("
                        "const char *, %s *)",
                     g->mark, name, TypeName(type), g->mark, ObjName(own),
                     TypeName(type));
    __CCCC_PUT(g, "{ char *part; if (__cccc_in_part($1, &part)) return 1;"
                  "  long result = (long)%s(part, &%s); free(part);"
                  "  if (__cccc_in_part_done($1, result)) return 1; }",
               ObjName(own), to);
    return true;
}

// Reads what the @owned pointer `to`, which is NULL, will lead to: an array whose
// length is stored in `count` with a `cast`, or a string or one value when that
// is NULL.
[[cccc::comptime]]
void __cccc_read_target(struct __cccc_derive *g, Type *base, const char *to,
                        const char *name, const char *count, const char *cast) {
    if (__cccc_is_named(base, "FILE") || __cccc_is_named(base, "DIR"))
        __cccc_unsupported(g, name, "is an open file");
    if (TypeKind(base) == TK_VOID || TypeKind(base) == TK_FUNC)
        __cccc_unsupported(g, name, TypeKind(base) == TK_VOID
                                        ? "points to void"
                                        : "points to a function");
    __cccc_check_target(g, base, name, count);
    int id = g->loops++;
    __cccc_put(g, "if (!__cccc_in_null($1)) {");
    if (__cccc_is_text(base) && count) {
        __CCCC_PUT(g, "long long n%d;"
                      "if (__cccc_in_new_string($1, (void *)&%s, &n%d)) return 1;"
                      "%s = %sn%d; if ((long long)%s != n%d) return 1;",
                   id, to, id, count, cast, id, count, id);
    } else if (__cccc_is_text(base)) {
        __CCCC_PUT(g, "if (__cccc_in_new_string($1, (void *)&%s, 0)) return 1;",
                   to);
    } else if (count) {
        // The length is at all times that of the zeroed elements there are.
        __CCCC_PUT(g, "long long n%d = 0, room%d = 0; bool first%d = true;"
                      "int more%d; %s = 0;"
                      "if (__cccc_in_open($1, true) ||"
                      "    __cccc_in_grow($1, (void *)&%s, &room%d, sizeof *%s))"
                      "  return 1;"
                      "while ((more%d = __cccc_in_more($1, true, &first%d)) > 0) {"
                      "  if (n%d == room%d &&"
                      "      __cccc_in_grow($1, (void *)&%s, &room%d, sizeof *%s))"
                      "    return 1;"
                      "  %s = %s(n%d + 1);"
                      "  if ((long long)%s != n%d + 1)"
                      "    { %s = %sn%d; return 1; }",
                   id, id, id, id, count, to, id, to, id, id, id, id, to, id, to,
                   count, cast, id, count, id, count, cast, id);
        __cccc_read_value(g, base, __cccc_format("%s[n%d]", to, id),
                          __cccc_format("%s[]", name), false);
        __CCCC_PUT(g, "n%d++; } if (more%d < 0) return 1;", id, id);
    } else if (__cccc_is_record(base) && TypeSize(base) < 0) {
        // Its own function comes with its definition.
        char *callee = __cccc_read_name(g, TypeCName(base), "new");
        Obj  *make   = FnPrototype(callee, GetType("int"));
        if (!TypeParamCount(ObjType(make))) {
            FnAddParam(make, "a",
                       __cccc_unkept(MakePointer(GetType("__cccc_in"))));
            FnAddParam(make, "b", __cccc_unkept(MakePointer(GetType("void"))));
        }
        PublishNode(make);
        __CCCC_PUT(g, "if (%s($1, (void *)&%s)) return 1;", callee, to);
    } else {
        __CCCC_PUT(g, "if (__cccc_in_new($1, (void *)&%s, sizeof *%s)) return 1;",
                   to, to);
        __cccc_read_value(g, base, __cccc_format("(*%s)", to), name, false);
    }
    __cccc_put(g, "}");
}

[[cccc::comptime]]
void __cccc_read_value(struct __cccc_derive *g, Type *type, const char *to,
                       const char *name, bool bits) {
    int kind = TypeKind(type);
    if (TypeIsAtomic(type))
        __cccc_unsupported(g, name, "is _Atomic");
    if (TypeIsVector(type))
        __cccc_unsupported(g, name, "is a vector");
    if (TypeIsConst(type) && bits)
        __cccc_unsupported(g, name, "is a const bit-field");
    if (TypeIsConst(type) && kind != TK_ARRAY)
        to = __cccc_plain(to);
    if (__cccc_is_record(type)) {
        if (__cccc_read_own(g, type, to, name))
            return;
        if (kind == TK_UNION)
            __cccc_unsupported(g, name, "is a union");
        __cccc_read_struct(g, type, __cccc_format("%s.", to),
                           __cccc_format("%s.", name));
    } else if (kind == TK_ARRAY) {
        int length = TypeArrayLen(type), id = g->loops++;
        if (length <= 0)
            __cccc_unsupported(g, name, "is an array without a length");
        if (__cccc_is_text(TypeBase(type))) {
            __CCCC_PUT(g, "if (__cccc_in_string($1, (char *)%s, %d, 0, false))"
                          "  return 1;",
                       to, length);
            return;
        }
        __CCCC_PUT(g, "{ int i%d = 0, more%d; bool first%d = true;"
                      "  if (__cccc_in_open($1, true)) return 1;"
                      "  while ((more%d = __cccc_in_more($1, true, &first%d)) > 0)"
                      "  { if (i%d == %d) return 1;",
                   id, id, id, id, id, id, length);
        __cccc_read_value(g, TypeBase(type), __cccc_format("%s[i%d]", to, id),
                          __cccc_format("%s[]", name), false);
        __CCCC_PUT(g, "i%d++; } if (more%d < 0) return 1;"
                      "if (i%d != %d) { $1->at--; return 1; } }",
                   id, id, id, length);
    } else if (kind == TK_PTR && ParamHasAttr(type, "owned")) {
        __cccc_read_target(g, TypeBase(type), to, name, 0, 0);
    } else if (kind == TK_PTR) {
        __cccc_unsupported(g, name,
                           ParamHasAttr(type, "content")
                               ? "is @content, and nothing would free what is "
                                 "read; make it @owned"
                               : "is a pointer without @owned");
    } else if (kind == TK_BLOCK) {
        __cccc_unsupported(g, name, "is a block");
    } else if (kind == TK_BOOL) {
        __CCCC_PUT(g, "{ bool v; if (__cccc_in_bool($1, &v)) return 1; %s = v; }",
                   to);
    } else if (kind == TK_FLOAT16) {
        __CCCC_PUT(g, "{ double v; if (__cccc_in_real($1, 8, &v)) return 1;"
                      "  %s = v; if (v - v == 0 && %s - %s != 0)"
                      "    return __cccc_in_unfit($1); }",
                   to, to, to);
    } else if (__cccc_is_real(type)) {
        __CCCC_PUT(g, "if (__cccc_in_real($1, sizeof(%s), (void *)&%s)) return 1;",
                   to, to);
    } else if (kind == TK_COMPLEX) {
        if (g->json)
            __cccc_unsupported(g, name, "is _Complex");
        __CCCC_PUT(g, "if (__cccc_in_complex($1, sizeof(%s) / 2, (void *)&%s))"
                      "  return 1;",
                   to, to);
    } else if (kind == TK_ENUM && EnumValueCount(type)) {
        __cccc_read_enum(g, type, to, bits);
    } else if ((kind >= TK_BOOL && kind <= TK_PTR) || kind == TK_BITINT) {
        if (g->json && TypeSize(type) > 8)
            __cccc_unsupported(g, name, "is an integer of more than 64 bits");
        __cccc_read_integer(g, type, to, bits);
    } else {
        __cccc_unsupported(g, name, "has a type it does not support");
    }
}

// The default of member `m` as a splice of the body, or NULL.
[[cccc::comptime]]
char *__cccc_default_of(struct __cccc_derive *g, Member *m, const char *name) {
    if (!MemberHasAttr(m, "default"))
        return 0;
    Node *value;
    WithFn(g->fn) { value = MemberDefault(m); }
    if (MemberHasAttr(m, "owned")) {
        // `(t = value, t)`
        Node   *given = NodeRhs(NodeLhs(value));
        int64_t address;
        while (given && NodeKind(given) == NK_CAST)
            given = NodeLhs(given);
        if (!given || !ConstIntValue(given, &address) || address)
            __CCCC_ERROR(g, "'%s' is @owned, so its default can only be NULL: "
                            "'destroy' would free any other",
                         g->mark, name);
    } else if (__cccc_owns(g, MemberType(m))) {
        __CCCC_ERROR(g, "'%s' owns something, so its default cannot be used",
                     g->mark, name);
    }
    g->extra = realloc(g->extra, (g->extras + 1) * sizeof *g->extra);
    g->extra[g->extras++] = value;
    return __cccc_format("$%d", g->extras + 3);
}

[[cccc::comptime]]
void __cccc_store_default(struct __cccc_derive *g, Member *m, const char *to,
                          const char *value) {
    if (MemberIsBitfield(m))
        __CCCC_PUT(g, "%s = %s;", to, value);
    else
        __CCCC_PUT(g, "__builtin_memcpy((void *)&%s, &%s, sizeof(%s));", to,
                   value, to);
}

// Gives the members that are left out their defaults.
[[cccc::comptime]]
void __cccc_read_skipped(struct __cccc_derive *g, Type *type, const char *in,
                         const char *name) {
    for (int i = 0; i < StructMemberCount(type); i++) {
        Member *m = StructMemberAt(type, i);
        if (!MemberName(m)) {
            if (__cccc_is_record(MemberType(m)))
                __cccc_read_skipped(g, MemberType(m), in, name);
            continue;
        }
        if (!MemberHasAttr(m, g->skip))
            continue;
        char *value =
            __cccc_default_of(g, m, __cccc_format("%s%s", name, MemberName(m)));
        if (value)
            __cccc_store_default(g, m, __cccc_format("%s%s", in, MemberName(m)),
                                 value);
    }
}

// Member `m`, a length, at `to` as something to assign to.
[[cccc::comptime]]
const char *__cccc_length_target(struct __cccc_derive *g, Member *m,
                                 const char *to) {
    if (!TypeIsConst(MemberType(m)))
        return to;
    if (MemberIsBitfield(m))
        __cccc_unsupported(g, MemberName(m), "is a const bit-field");
    return __cccc_plain(to);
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
void __cccc_read_member(struct __cccc_derive *g, Type *type, Member *m,
                        const char *in, const char *name) {
    const char *to     = __cccc_format("%s%s", in, MemberName(m));
    const char *called = __cccc_format("%s%s", name, MemberName(m));
    if (!MemberHasAttr(m, "owned")) {
        if (MemberHasAttr(m, "content"))
            __cccc_unsupported(g, called, "is @content, and nothing would free "
                                          "what is read; make it @owned");
        __cccc_read_value(g, MemberType(m), to, called, MemberIsBitfield(m));
        return;
    }
    if (MemberHasAttr(m, "free_with"))
        __cccc_unsupported(g, called, "is @free_with, and is read with malloc");
    if (TypeIsAtomic(MemberType(m)))
        __cccc_unsupported(g, called, "is _Atomic");
    const char *length = __cccc_length_name(g, m, called);
    const char *count = 0, *cast = 0;
    if (length) {
        Member *n = __cccc_find(type, length);
        count     = __cccc_length_target(g, n, __cccc_format("%s%s", in, length));
        cast      = __cccc_cast_like(count, MemberIsBitfield(n));
    }
    __cccc_read_target(g, TypeBase(MemberType(m)), to, called, count, cast);
}

// Reads the struct at `in`, as `$2->`, which is zero.
[[cccc::comptime]]
void __cccc_read_struct(struct __cccc_derive *g, Type *type, const char *in,
                        const char *name) {
    const char *shown = TypeName(type) ? TypeName(type) : name;
    __cccc_enter_struct(g, type, shown);
    Member **members = malloc(512 * sizeof *members);
    int      count   = __cccc_collect(g, type, members, 0, shown);
    if (g->check)
        g->check(g, members, count);

    // array_of[i] is the array whose length member i is, or -1. The array of a
    // length that is left out has unlisted[i].
    int  *array_of = malloc((count + 1) * sizeof *array_of);
    bool *unlisted = malloc((count + 1) * sizeof *unlisted);
    for (int i = 0; i < count; i++)
        array_of[i] = -1;
    for (int j = 0; j < count; j++) {
        unlisted[j] = false;
        if (!MemberHasAttr(members[j], "owned"))
            continue;
        const char *length = __cccc_length_name(
            g, members[j], __cccc_format("%s%s", name, MemberName(members[j])));
        if (!length)
            continue;
        unlisted[j] = true;
        for (int k = 0; k < j; k++) {
            const char *other = MemberHasAttr(members[k], "owned")
                                    ? __cccc_length_name(g, members[k], name)
                                    : 0;
            if (other && !strcmp(other, length))
                __CCCC_ERROR(g, "'%s' is the length of both '%s' and '%s'; mark "
                                "one of them @%s",
                             g->mark, length, MemberName(members[k]),
                             MemberName(members[j]), g->skip);
        }
        for (int i = 0; i < count; i++)
            if (!strcmp(MemberName(members[i]), length)) {
                array_of[i] = j;
                unlisted[j] = false;
            }
    }

    int id = g->loops++;
    __CCCC_PUT(g, "{ bool seen%d[%d] = {0}, first%d = true; int more%d;", id,
               count + 1, id, id);
    for (int i = 0; i < count; i++)
        if (array_of[i] >= 0)
            __CCCC_PUT(g, "long long want%d_%d = 0; const char *at%d_%d = 0;", id,
                       i, id, i);
    __cccc_read_skipped(g, type, in, name);
    __CCCC_PUT(g, "if (__cccc_in_open($1, false)) return 1;"
                  "while ((more%d = __cccc_in_more($1, false, &first%d)) > 0) {"
                  "  __cccc_key key%d; if (__cccc_in_name($1, &key%d)) return 1;",
               id, id, id, id);
    for (int i = 0; i < count; i++) {
        __CCCC_PUT(g, "if (__cccc_key_is($1, &key%d, \"%s\")) {"
                      "  if (seen%d[%d]) { $1->at = key%d.begin; return 1; }"
                      "  seen%d[%d] = true;",
                   id, __cccc_literal(__cccc_key_of(g, members[i])), id, i, id, id,
                   i);
        if (array_of[i] >= 0)
            __CCCC_PUT(g, "if (__cccc_in_signed($1, &want%d_%d)) return 1;"
                          "at%d_%d = $1->token;",
                       id, i, id, i);
        else
            __cccc_read_member(g, type, members[i], in, name);
        __cccc_put(g, "continue; }");
    }
    if (g->json)
        __cccc_put(g, "if (__cccc_in_skip($1)) return 1; }");
    else
        __CCCC_PUT(g, "$1->at = key%d.begin; return 1; }", id);
    __CCCC_PUT(g, "if (more%d < 0) return 1;", id);

    for (int i = 0; i < count; i++) {
        const char *field  = MemberName(members[i]);
        const char *to     = __cccc_format("%s%s", in, field);
        char       *value  = __cccc_default_of(g, members[i],
                                               __cccc_format("%s%s", name, field));
        if (array_of[i] < 0) {
            __CCCC_PUT(g, "if (!seen%d[%d]) {", id, i);
            if (value)
                __cccc_store_default(g, members[i], to, value);
            else
                __cccc_put(g, "$1->at--; return 1;");
            __cccc_put(g, "}");
            continue;
        }
        const char *array =
            __cccc_format("%s%s", in, MemberName(members[array_of[i]]));
        to               = __cccc_length_target(g, members[i], to);
        const char *cast = __cccc_cast_like(to, MemberIsBitfield(members[i]));
        __CCCC_PUT(g, "if (seen%d[%d]) {"
                      "  if (%s && %s != (want%d_%d > 0 ? want%d_%d : 0))"
                      "    { $1->at = at%d_%d; return 1; }"
                      "  __typeof__(%s + 0) had = %s; %s = %swant%d_%d;"
                      "  if ((long long)%s != want%d_%d)"
                      "    { %s = %shad; $1->at = at%d_%d; return 1; }"
                      "} else if (!%s) {",
                   id, i, array, to, id, i, id, i, id, i, to, to, to, cast, id, i,
                   to, id, i, to, cast, id, i, array);
        if (value)
            __cccc_store_default(g, members[i], to, value);
        __cccc_put(g, "}");
    }
    __cccc_put(g, "}");
    g->depth--;
}

// `long T_<mark>(const char *a, T *b)`, and what other generated functions call.
[[cccc::comptime]]
void __cccc_read_function(struct __cccc_derive *g, AttrTarget *target) {
    Type *type  = __cccc_derive_target(g, target);
    Type *input = __cccc_unkept(MakePointer(GetType("__cccc_in")));
    Type *self  = __cccc_unkept(MakePointer(type));
    char *read  = __cccc_read_name(g, g->type_name, "read");
    Obj  *whole = MakeFunction(__cccc_format("%s_%s", g->type_name, g->mark),
                               GetType("long"));
    FnAddParam(whole, "a", __cccc_unkept(MakePointer(MakeConst(GetType("char")))));
    FnAddParam(whole, "b", self);
    AddAttribute(whole, "gnu::weak");
    PublishNode(whole);
    RegisterStaticMethod(whole, type, g->mark);
    g->fn = MakeFunction(read, GetType("int"));
    FnAddParam(g->fn, "a", input);
    FnAddParam(g->fn, "b", self);
    AddAttribute(g->fn, "gnu::weak");
    PublishNode(g->fn);
    RegisterStaticMethod(g->fn, type, __cccc_format("__cccc_%s", g->mark));

    g->walked[0] = type;
    __cccc_put(g, "{");
    __cccc_read_struct(g, type, "$2->", "");
    __cccc_put(g, "return 0; }");
    __cccc_derive_body(g);

    // The caller frees `t` through its destroy, which a mark below may define.
    char *release = "";
    if (__cccc_owns(g, type)) {
        if (__cccc_method_of(g, type, "destroy")) {
            release = "t.destroy();";
        } else {
            release = __cccc_format("%s_destroy(&t);", g->type_name);
            __cccc_publish_destroy(g, type);
        }
    }
    WithFn(whole) {
        FnSetBody(whole,
                  Quote(__cccc_format(
                            "{ __cccc_in in = {.start = $1, .at = $1, .json = %s};"
                            "  __typeof__(*$2) t;"
                            "  __builtin_memset((void *)&t, 0, sizeof t);"
                            "  int failed = %s(&in, &t);"
                            "  if (!failed) { __cccc_in_space(&in);"
                            "                 failed = *in.at != 0; }"
                            "  if (failed) { %s return in.no_memory ? -1"
                            "                        : in.at - in.start + 1; }"
                            "  __builtin_memcpy((void *)$2, (const void *)&t,"
                            "                   sizeof t);"
                            "  return 0; }",
                            g->json ? "true" : "false", read, release),
                        MakeParamRef(whole, "a"), MakeParamRef(whole, "b")));
    }

    // For a struct that owns one of these before its definition.
    Obj *make = MakeFunction(__cccc_read_name(g, g->type_name, "new"),
                             GetType("int"));
    FnAddParam(make, "a", input);
    FnAddParam(make, "b", __cccc_unkept(MakePointer(GetType("void"))));
    AddAttribute(make, "gnu::weak");
    PublishNode(make);
    WithFn(make) {
        FnSetBody(make, Quote(__cccc_format(
                                  "{ if (__cccc_in_new($1, $2, sizeof(%s)))"
                                  "    return 1;"
                                  "  void *p; __builtin_memcpy(&p, $2, sizeof p);"
                                  "  return %s($1, p); }",
                                  TypeKind(type) && AttrTargetKind(target) ==
                                                        ATTR_TARGET_TYPEDEF
                                      ? g->type_name
                                      : __cccc_format("struct %s", g->type_name),
                                  read),
                              MakeParamRef(make, "a"), MakeParamRef(make, "b")));
    }
}

#endif // __CCCC_DERIVE_READ_H
