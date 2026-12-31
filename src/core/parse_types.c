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

// Declarator and type grammar: declaration specifiers, pointers,
// declarators, array/function suffixes, struct/union/enum declarations,
// and the __attribute__/[[...]] attribute-application subsystem that
// declarator parsing drives.

#include <float.h>
#include "./parse_internal.h"
#include "host.h"

DeclKw declspec_kw(Token *tok) {
    const char *s = tok->loc;
    switch (tok->len) {
        case 3: // int
            if (s[0] == 'i' && s[1] == 'n' && s[2] == 't')
                return DK_INT;
            break;
        case 4: // auto, bool, char, enum, long, void
            switch (s[0]) {
                case 'a':
                    if (s[1] == 'u' && s[2] == 't' && s[3] == 'o')
                        return DK_AUTO;
                    break;
                // bool is only a keyword in C23; below C23 it is downgraded to
                // TK_IDENT in convert_pp_tokens so it can be used as an
                // identifier.
                case 'b':
                    if (s[1] == 'o' && s[2] == 'o' && s[3] == 'l')
                        return tok->kind == TK_KEYWORD ? DK_BOOL : DK_NONE;
                    break;
                case 'c':
                    if (s[1] == 'h' && s[2] == 'a' && s[3] == 'r')
                        return DK_CHAR;
                    break;
                case 'e':
                    if (s[1] == 'n' && s[2] == 'u' && s[3] == 'm')
                        return DK_ENUM;
                    break;
                case 'l':
                    if (s[1] == 'o' && s[2] == 'n' && s[3] == 'g')
                        return DK_LONG;
                    break;
                case 'v':
                    if (s[1] == 'o' && s[2] == 'i' && s[3] == 'd')
                        return DK_VOID;
                    break;
            }
            break;
        case 5: // _Bool, const, float, short, union
            switch (s[0]) {
                case '_':
                    if (memcmp(s + 1, "Bool", 4) == 0)
                        return DK_BOOL;
                    break;
                case 'c':
                    if (memcmp(s + 1, "onst", 4) == 0)
                        return DK_CONST;
                    break;
                case 'f':
                    if (memcmp(s + 1, "loat", 4) == 0)
                        return DK_FLOAT;
                    break;
                case 's':
                    if (memcmp(s + 1, "hort", 4) == 0)
                        return DK_SHORT;
                    break;
                case 'u':
                    if (memcmp(s + 1, "nion", 4) == 0)
                        return DK_UNION;
                    break;
            }
            break;
        case 6: // double, extern, inline, signed, static, struct, typeof
            switch (s[0]) {
                case 'd':
                    if (memcmp(s + 1, "ouble", 5) == 0)
                        return DK_DOUBLE;
                    break;
                case 'e':
                    if (memcmp(s + 1, "xtern", 5) == 0)
                        return DK_EXTERN;
                    break;
                case 'i':
                    if (memcmp(s + 1, "nline", 5) == 0)
                        return DK_INLINE;
                    break;
                case 's':
                    if (memcmp(s + 1, "igned", 5) == 0)
                        return DK_SIGNED;
                    if (memcmp(s + 1, "tatic", 5) == 0)
                        return DK_STATIC;
                    if (memcmp(s + 1, "truct", 5) == 0)
                        return DK_STRUCT;
                    break;
                case 't':
                    if (memcmp(s + 1, "ypeof", 5) == 0)
                        return DK_TYPEOF;
                    break;
            }
            break;
        case 7: // _Atomic, __block, _BitInt, alignas, typedef
            if (s[0] == 'a' && memcmp(s + 1, "lignas", 6) == 0)
                return tok->kind == TK_KEYWORD ? DK_ALIGNAS : DK_NONE;
            if (s[0] == '_') {
                if (s[1] == 'A' && memcmp(s + 2, "tomic", 5) == 0)
                    return DK_ATOMIC;
                if (s[1] == '_' && memcmp(s + 2, "block", 5) == 0)
                    return DK_BLOCK_VAR;
                if (s[1] == 'B' && memcmp(s + 2, "itInt", 5) == 0)
                    return DK_BITINT;
            } else if (s[0] == 't' && memcmp(s + 1, "ypedef", 6) == 0) {
                return DK_TYPEDEF;
            }
            break;
        case 8: // _Alignas, _Complex, __thread, __typeof, register, restrict,
                // unsigned, volatile
            switch (s[0]) {
                case '_':
                    switch (s[1]) {
                        case 'A':
                            if (memcmp(s + 2, "lignas", 6) == 0)
                                return DK_ALIGNAS;
                            break;
                        case 'C':
                            if (memcmp(s + 2, "omplex", 6) == 0)
                                return DK_COMPLEX;
                            break;
                        case 'F':
                            if (memcmp(s + 2, "loat16", 6) == 0)
                                return DK_FLOAT16;
                            break;
                        case '_':
                            if (memcmp(s + 2, "thread", 6) == 0)
                                return DK_TLS;
                            if (memcmp(s + 2, "typeof", 6) == 0)
                                return DK_TYPEOF;
                            break;
                    }
                    break;
                case 'r':
                    if (memcmp(s + 1, "egister", 7) == 0)
                        return DK_REGISTER;
                    if (memcmp(s + 1, "estrict", 7) == 0)
                        return DK_RESTRICT;
                    break;
                case 'u':
                    if (memcmp(s + 1, "nsigned", 7) == 0)
                        return DK_UNSIGNED;
                    break;
                case 'v':
                    if (memcmp(s + 1, "olatile", 7) == 0)
                        return DK_VOLATILE;
                    break;
            }
            // __int128 — GNU 128-bit signed integer (combines with
            // signed/unsigned)
            if (memcmp(s, "__int128", 8) == 0)
                return DK_INT128;
            break;
        case 9: // _Noreturn, constexpr
            switch (s[0]) {
                case '_':
                    if (memcmp(s + 1, "Noreturn", 8) == 0)
                        return DK_NORETURN;
                    break;
                // constexpr is only a keyword in C23; below C23 it is
                // downgraded to TK_IDENT in convert_pp_tokens so it can be used
                // as an identifier.
                case 'c':
                    if (memcmp(s + 1, "onstexpr", 8) == 0)
                        return tok->kind == TK_KEYWORD ? DK_CONSTEXPR : DK_NONE;
                    break;
            }
            break;
        case 10: // __restrict, __typeof__, _Imaginary, _Decimal32, _Decimal64, __int128_t
            if (s[0] == '_') {
                if (s[1] == '_' && memcmp(s + 2, "restrict", 8) == 0)
                    return DK_RESTRICT;
                if (s[1] == '_' && memcmp(s + 2, "typeof__", 8) == 0)
                    return DK_TYPEOF;
                if (s[1] == 'I' && memcmp(s + 2, "maginary", 8) == 0)
                    return DK_IMAGINARY;
                if (s[1] == 'D' && memcmp(s + 2, "ecimal32", 8) == 0)
                    return DK_DECIMAL32;
                if (s[1] == 'D' && memcmp(s + 2, "ecimal64", 8) == 0)
                    return DK_DECIMAL64;
                if (s[1] == '_' && memcmp(s + 2, "int128_t", 8) == 0)
                    return DK_INT128;
            }
            break;
        case 11: // _Decimal128, __uint128_t, __auto_type
            if (memcmp(s, "__auto_type", 11) == 0)
                return DK_AUTO_TYPE;
            if (s[0] == '_' && s[1] == 'D' &&
                memcmp(s + 2, "ecimal128", 9) == 0)
                return DK_DECIMAL128;
            if (s[0] == '_' && s[1] == '_' &&
                memcmp(s + 2, "uint128_t", 9) == 0)
                return DK_INT128;
            break;
        case 12: // __restrict__, thread_local
            if (memcmp(s, "__restrict__", 12) == 0)
                return DK_RESTRICT;
            if (memcmp(s, "thread_local", 12) == 0)
                return tok->kind == TK_KEYWORD ? DK_TLS : DK_NONE;
            break;
        case 13: // _Thread_local, typeof_unqual
            switch (s[0]) {
                case '_':
                    if (memcmp(s + 1, "Thread_local", 12) == 0)
                        return DK_TLS;
                    break;
                case 't':
                    if (memcmp(s + 1, "ypeof_unqual", 12) == 0)
                        return DK_TYPEOF_UNQUAL;
                    break;
            }
            break;
    }
    return DK_NONE;
}

static Type *enum_specifier(VirtualMachine *vm, Token **rest, Token *tok,
                            VarAttr *lead, bool *defined);
static Type *struct_decl(VirtualMachine *vm, Token **rest, Token *tok,
                         bool bare_decl, VarAttr *lead, bool *defined);
static Type *typeof_specifier(VirtualMachine *vm, Token **rest, Token *tok);
static Type *typeof_unqual_specifier(VirtualMachine *vm, Token **rest,
                                     Token *tok);
static Type *union_decl(VirtualMachine *vm, Token **rest, Token *tok,
                        bool bare_decl, VarAttr *lead, bool *defined);

// declspec = ("void" | "_Bool" | "char" | "short" | "int" | "long"
//             | "typedef" | "static" | "extern" | "inline"
//             | "_Thread_local" | "__thread"
//             | "signed" | "unsigned"
//             | struct-decl | union-decl | typedef-name
//             | enum-specifier | typeof-specifier
//             | "const" | "volatile" | "auto" | "register" | "restrict"
//             | "__restrict" | "__restrict__" | "_Noreturn")+
//
// The order of typenames in a type-specifier doesn't matter. For
// example, `int long static` means the same as `static long int`.
// That can also be written as `static long` because you can omit
// `int` if `long` or `short` are specified. However, something like
// `char int` is not a valid type specifier. We have to accept only a
// limited combinations of the typenames.
//
// In this function, we count the number of occurrences of each typename
// while keeping the "current" type object that the typenames up
// until that point represent. When we reach a non-typename token,
// we returns the current type object.
static Token *skip_optional_args(Token *tok);
static Type  *mode_type(VirtualMachine *vm, Type *ty, Token *mode);
static Type  *vector_type(VirtualMachine *vm, Type *ty, long long bytes,
                          Token *tok);
static void   add_opaque(VirtualMachine *vm, VarAttr *attr, const char *prefix,
                         Token *start, Token *end, const char *suffix);
static void   take_lead_attrs(Type *ty, VarAttr *lead);

static Token *skip_c23_attributes(Token *tok) {
    while (equal(tok, "[") && equal(tok->next, "[")) {
        int depth = 0;
        do {
            depth += equal(tok, "[") - equal(tok, "]");
            tok = tok->next;
        } while (depth > 0 && tok->kind != TK_EOF);
    }
    return tok;
}

// Whether `tok`, a typedef name after `auto`, is the name being declared
// (`auto T = 1;`) and not the type (`auto T x = 1;`).
static bool names_inferred_object(Token *tok) {
    tok = skip_c23_attributes(tok->next);
    while (equal(tok, "__attribute__"))
        tok = skip_c23_attributes(skip_optional_args(tok->next));
    return equal(tok, "=");
}

typedef enum { DECL_ORDINARY, DECL_PARAM, DECL_STATIC } DeclaratorKind;

static Type *any_declarator(VirtualMachine *vm, Token **rest, Token *tok,
                            Type *ty, DeclName *dn, DeclaratorKind kind);

// `auto` as a storage class, beside a type.
static void check_auto_storage_class(VirtualMachine *vm, const VarAttr *attr,
                                     Token *tok) {
    if (!attr || attr->in_member_list)
        error_tok(vm, tok,
                  "storage class specifier is not allowed in this context");
    if (attr->is_typedef || attr->is_static || attr->is_extern ||
        attr->is_register || attr->is_tls || attr->is_constexpr)
        error_tok(vm, tok,
                  "'auto' beside a type cannot be combined with another "
                  "storage class");
}

// C17 6.7.5p2. The `aligned` attribute may stand in these places.
void refuse_alignas(VirtualMachine *vm, const VarAttr *attr,
                    const char *where) {
    if (attr->alignas_tok)
        error_tok(vm, attr->alignas_tok, "%.*s is not allowed on %s",
                  (int)attr->alignas_tok->len, attr->alignas_tok->loc, where);
}

static int alignment_expr(VirtualMachine *vm, Token **rest, Token *tok) {
    int align = const_int_expr(vm, rest, tok);
    if (align < 0 || align == INT_MAX || align & (align - 1))
        error_tok(vm, tok,
                  "alignment is not a power of two that fits in an int");
    return align;
}

Type *declspec(VirtualMachine *vm, Token **rest, Token *tok, VarAttr *attr) {
    Token *start = tok;
    // A type-name has no VarAttr, but its cleanup attribute still applies.
    VarAttr  type_name_attr = {};
    VarAttr *spec_attr      = attr ? attr : &type_name_attr;

    // We use a single integer as counters for all typenames.
    // For example, bits 0 and 1 represents how many times we saw the
    // keyword "void" so far. With this, we can use a switch statement
    // as you can see below.
    enum {
        VOID      = 1 << 0,
        BOOL      = 1 << 2,
        CHAR      = 1 << 4,
        SHORT     = 1 << 6,
        INT       = 1 << 8,
        LONG      = 1 << 10,
        FLOAT     = 1 << 12,
        DOUBLE    = 1 << 14,
        OTHER     = 1 << 16,
        SIGNED    = 1 << 17,
        UNSIGNED  = 1 << 18,
        COMPLEX   = 1 << 19,
        IMAGINARY = 1 << 20,
    };

    Type     *ty           = ty_int;
    int       counter      = 0;
    int       bitint_width = 0;
    bool      is_atomic    = false;
    bool      is_const     = false;
    bool      is_volatile  = false;
    Token    *auto_tok     = NULL;

    // once a type specifier is already established (counter != 0), the
    // token being probed here can only be this declaration's own declarator
    // name -- and if it is a plain identifier, declspec_kw() returns DK_NONE
    // and that branch's first act is `if (counter) goto declspec_done;`, so
    // the lookup's result is discarded unconditionally. Suppressing
    // demand-driven splice in that case cannot change any accepted/rejected
    // program; it only stops a bare declarator name that happens to be in the
    // comptime declaration index (e.g. an anonymous `typedef enum { ... }
    // Name;` in a header reached both `an include in a comptime block` and via
    // a-forwarded second input) from re-splicing its whole declaration
    // and redeclaring its enumerators.
    while (is_typename_ex(vm, tok, /*allow_splice=*/counter == 0) ||
           equal(tok, "__attribute__") ||
           (equal(tok, "[") && equal(tok->next, "["))) {
        if (equal(tok, "__attribute__")) {
            tok = attribute_list(vm, tok, NULL, spec_attr);
            continue;
        }
        if (equal(tok, "__declspec") && equal(tok->next, "(")) {
            Token *end = skip_optional_args(tok->next);
            if (!vm->compiler.in_type_lookahead)
                add_opaque(vm, spec_attr, "", tok, end, "");
            tok = end;
            continue;
        }
        if (equal(tok, "[") && equal(tok->next, "[")) {
            Obj   *saved_cleanup = attr ? attr->cleanup_fn : NULL;
            Token *attr_tok      = tok;
            tok                  = c23_attribute_list(vm, tok, NULL, spec_attr);
            // After a type specifier, a C23 attribute appertains to the type.
            if (counter && attr && attr->cleanup_fn != saved_cleanup) {
                attr->cleanup_fn = saved_cleanup;
                cleanup_on_type(vm, attr_tok);
            }
            continue;
        }

        DeclKw dk = declspec_kw(tok);
        switch (dk) {
            case DK_TYPEDEF:
            case DK_STATIC:
            case DK_EXTERN:
            case DK_INLINE:
            case DK_TLS:
            case DK_CONSTEXPR:
            case DK_BLOCK_VAR:
                if (!attr)
                    error_tok(vm, tok,
                              "storage class specifier is not allowed in this "
                              "context");
                if (dk == DK_TYPEDEF)
                    attr->is_typedef = true;
                else if (dk == DK_STATIC)
                    attr->is_static = true;
                else if (dk == DK_EXTERN)
                    attr->is_extern = true;
                else if (dk == DK_INLINE) {
                    if (vm->compiler.c_std < CCCC_STD_C99 &&
                        !vm->compiler.c_std_gnu && !tok->origin)
                        error_tok(vm, tok,
                                  "'inline' is not available before C99");
                    attr->is_inline = true;
                } else if (dk == DK_CONSTEXPR)
                    attr->is_constexpr = true;
                else if (dk == DK_BLOCK_VAR)
                    attr->is_block_var = true;
                else {
                    attr->is_tls = true;
                }
                if (attr->is_typedef && attr->is_static + attr->is_extern +
                                                attr->is_inline + attr->is_tls >
                                            1)
                    error_tok(vm, tok,
                              "typedef may not be used together with static,"
                              " extern, inline, __thread or _Thread_local");
                if (attr->is_typedef && attr->is_constexpr)
                    error_tok(
                        vm, tok,
                        "typedef may not be used together with constexpr");
                if (attr->is_block_var &&
                    (attr->is_static || attr->is_extern || attr->is_tls))
                    error_tok(vm, tok,
                              "__block may not be used together with static,"
                              " extern, __thread or _Thread_local");
                tok = tok->next;
                continue;
            case DK_CONST:
                is_const = true;
                tok      = tok->next;
                continue;
            case DK_VOLATILE:
                is_volatile = true;
                tok         = tok->next;
                continue;
            case DK_AUTO:
                auto_tok = tok;
                tok      = tok->next;
                continue;
            case DK_AUTO_TYPE:
                if (counter != 0)
                    error_tok(
                        vm, tok,
                        "cannot combine '__auto_type' with other type "
                        "specifiers");
                if (attr) {
                    attr->is_auto          = true;
                    attr->is_gnu_auto_type = true;
                }
                ty      = ty_auto;
                counter = OTHER;
                tok     = tok->next;
                continue;
            case DK_REGISTER:
                if (attr)
                    attr->is_register = true;
                tok = tok->next;
                continue;
            case DK_RESTRICT:
                tok = tok->next;
                continue;
            case DK_NORETURN:
                attr->is_noreturn = true;
                tok               = tok->next;
                continue;
            case DK_ATOMIC:
                // TODO(#644): this warning looks out of date
                warn_tok(vm, tok, CCCC_WARN_IGNORED_FEATURES,
                         "'_Atomic' is parsed but non-atomic — "
                         "loads and stores are not atomic");
                tok = tok->next;
                if (equal(tok, "(")) {
                    ty      = typename(vm, &tok, tok->next);
                    tok     = skip(vm, tok, ")");
                    counter = OTHER;
                }
                is_atomic = true;
                continue;
            case DK_ALIGNAS:
                if (!attr)
                    error_tok(vm, tok,
                              "_Alignas is not allowed in this context");
                attr->alignas_tok = tok;
                tok = skip(vm, tok->next, "(");
                if (is_typename(vm, tok) && !cc_is_construction(vm, tok))
                    attr->align = type_alignof(typename(vm, &tok, tok));
                else
                    attr->align = alignment_expr(vm, &tok, tok);
                tok = skip(vm, tok, ")");
                continue;
            case DK_BITINT: {
                // _BitInt(N) — must be C23; unsigned/signed must precede
                // _BitInt
                Token *bitint_tok = tok;
                tok               = tok->next; // consume _BitInt
                tok               = skip(vm, tok, "(");
                bitint_width      = const_int_expr(vm, &tok, tok);
                tok               = skip(vm, tok, ")");
                ty                = bitint_type(vm, bitint_tok, bitint_width,
                                                (bool)(counter & UNSIGNED));
                counter           = OTHER;
                continue;
            }
            case DK_INT128: {
                // GNU __int128 / __int128_t / __uint128_t, mapped onto
                // _BitInt(128).
                // __uint128_t is always unsigned; __int128 honours a preceding
                // signed/unsigned specifier; __int128_t is always signed.
                bool is_unsigned;
                if (tok->len == 11)      // __uint128_t
                    is_unsigned = true;
                else if (tok->len == 10) // __int128_t
                    is_unsigned = false;
                else                     // __int128 [+ signed/unsigned]
                    is_unsigned = (counter & UNSIGNED) != 0;
                ty      = bitint_type(vm, tok, 128, is_unsigned);
                tok     = tok->next;
                counter = OTHER;
                continue;
            }
            case DK_STRUCT:
            case DK_UNION:
            case DK_ENUM:
            case DK_TYPEOF:
            case DK_TYPEOF_UNQUAL:
            case DK_NONE:
            case DK_DECIMAL32:
            case DK_DECIMAL64:
            case DK_DECIMAL128:
            case DK_FLOAT16: {
                Type *ty2 = (dk == DK_NONE) ? find_typedef(vm, tok) : NULL;
                if (counter || (dk == DK_NONE && auto_tok &&
                                vm->compiler.c_std >= CCCC_STD_C23 &&
                                names_inferred_object(tok)))
                    goto declspec_done;
                // C11 6.7.2.3p7: a lone `struct S;` declares S in this scope.
                bool bare_decl = attr && !attr->in_member_list && tok == start;
                bool defined   = false;
                if (dk == DK_STRUCT)
                    ty = struct_decl(vm, &tok, tok->next, bare_decl, spec_attr,
                                     &defined);
                else if (dk == DK_UNION)
                    ty = union_decl(vm, &tok, tok->next, bare_decl, spec_attr,
                                    &defined);
                else if (dk == DK_ENUM)
                    ty = enum_specifier(vm, &tok, tok->next, spec_attr, &defined);
                else if (dk == DK_TYPEOF)
                    ty = typeof_specifier(vm, &tok, tok->next);
                else if (dk == DK_TYPEOF_UNQUAL)
                    ty = typeof_unqual_specifier(vm, &tok, tok->next);
                else if (dk == DK_DECIMAL32) {
                    ty  = ty_decimal32;
                    tok = tok->next;
                } else if (dk == DK_DECIMAL64) {
                    ty  = ty_decimal64;
                    tok = tok->next;
                } else if (dk == DK_DECIMAL128) {
                    ty  = ty_decimal128;
                    tok = tok->next;
                } else if (dk == DK_FLOAT16) {
                    ty  = ty_float16;
                    tok = tok->next;
                } else {
                    VarScope *sc = find_var(vm, tok);
                    if (!vm->compiler.in_type_lookahead && sc &&
                        sc->is_deprecated)
                        warn_deprecated_use(
                            vm, tok, arena_strndup(vm, tok->loc, tok->len),
                            sc->deprecated_msg);
                    ty  = sc && sc->is_deprecated
                              ? type_after_deprecated_use(vm, ty2)
                              : ty2;
                    tok = tok->next;
                }
                if (attr)
                    attr->ms_member_spec =
                        dk == DK_STRUCT || dk == DK_UNION || dk == DK_NONE;
                if (attr && (dk == DK_ENUM ||
                             ((dk == DK_STRUCT || dk == DK_UNION) &&
                              type_agg(ty)->struct_tag)))
                    attr->declares_tag = true;
                if (defined && attr) {
                    attr->defines_tag = true;
                    attr->anon_aggregate =
                        (dk == DK_STRUCT || dk == DK_UNION) &&
                        !type_agg(ty)->struct_tag;
                }
                counter += OTHER;
                continue;
            }
            case DK_VOID:
                counter += VOID;
                break;
            case DK_BOOL:
                counter += BOOL;
                break;
            case DK_CHAR:
                counter += CHAR;
                break;
            case DK_SHORT:
                counter += SHORT;
                break;
            case DK_INT:
                counter += INT;
                break;
            case DK_LONG:
                if ((counter & LONG) && vm->compiler.c_std < CCCC_STD_C99 &&
                    !vm->compiler.in_type_lookahead)
                    warn_tok(vm, tok, CCCC_WARN_PEDANTIC,
                             "'long long' is a C99 extension");
                counter += LONG;
                break;
            case DK_FLOAT:
                counter += FLOAT;
                break;
            case DK_DOUBLE:
                counter += DOUBLE;
                break;
            case DK_COMPLEX:
                counter += COMPLEX;
                break;
            case DK_IMAGINARY:
                counter += IMAGINARY;
                break;
            case DK_SIGNED:
                counter |= SIGNED;
                break;
            case DK_UNSIGNED:
                counter |= UNSIGNED;
                break;
            default:
                unreachable();
        }

        switch (counter) {
            case VOID:
                ty = ty_void;
                break;
            case BOOL:
                ty = ty_bool;
                break;
            case CHAR:
                ty = ty_char;
                break;
            case SIGNED + CHAR:
                ty = ty_schar;
                break;
            case UNSIGNED + CHAR:
                ty = ty_uchar;
                break;
            case SHORT:
            case SHORT + INT:
            case SIGNED + SHORT:
            case SIGNED + SHORT + INT:
                ty = ty_short;
                break;
            case UNSIGNED + SHORT:
            case UNSIGNED + SHORT + INT:
                ty = ty_ushort;
                break;
            case INT:
            case SIGNED:
            case SIGNED + INT:
                ty = ty_int;
                break;
            case UNSIGNED:
            case UNSIGNED + INT:
                ty = ty_uint;
                break;
            case LONG:
            case LONG + INT:
            case SIGNED + LONG:
            case SIGNED + LONG + INT:
                ty = ty_long;
                break;
            // `long long` is its own type (the LONG carry trick above makes
            // these case constants distinct from the single-`long` ones).
            case LONG + LONG:
            case LONG + LONG + INT:
            case SIGNED + LONG + LONG:
            case SIGNED + LONG + LONG + INT:
                ty = ty_llong;
                break;
            case UNSIGNED + LONG:
            case UNSIGNED + LONG + INT:
                ty = ty_ulong;
                break;
            case UNSIGNED + LONG + LONG:
            case UNSIGNED + LONG + LONG + INT:
                ty = ty_ullong;
                break;
            case FLOAT:
                ty = ty_float;
                break;
            case FLOAT + COMPLEX:
            case FLOAT + IMAGINARY:
                ty = ty_fcomplex;
                break;
            case DOUBLE:
                ty = ty_double;
                break;
            case DOUBLE + COMPLEX:
            case DOUBLE + IMAGINARY:
            case COMPLEX:
            case IMAGINARY:
                ty = ty_dcomplex;
                break;
            case LONG + DOUBLE:
                ty = ty_ldouble;
                break;
            case COMPLEX + LONG:
            case IMAGINARY + LONG:
                // `_Complex`/`_Imaginary` seen before `double`.
                // C23 6.7.2p2 makes specifier order irrelevant, so this is
                // just `long double _Complex` mid-parse -- defer, exactly as
                // the `LONG + DOUBLE` case above defers the mirror order.
                // `ty` keeps its previous value; the concrete type is set
                // when `double` arrives (`LONG + DOUBLE + COMPLEX` below).
                // If `double` never arrives, the check at `declspec_done:`
                // rejects it: `_Complex long` with no `double` is GNU's
                // complex-integer extension, which cccc does not support.
                break;
            case LONG + DOUBLE + COMPLEX:
            case LONG + DOUBLE + IMAGINARY:
                ty = ty_ldcomplex;
                break;
            default:
                error_tok(vm, tok, "invalid type");
        }

        tok = tok->next;
    }
declspec_done:
    // Without a type `auto` infers one, beside a type it is a storage class.
    if (auto_tok && vm->compiler.c_std >= CCCC_STD_C23) {
        if (counter == 0) {
            if (attr)
                attr->is_auto = true;
            ty      = ty_auto;
            counter = OTHER;
        } else {
            check_auto_storage_class(vm, attr, auto_tok);
        }
    }
    if (attr)
        attr->auto_tok = auto_tok;
    if (counter == 0 && tok->kind == TK_IDENT &&
        (tok->next->kind == TK_IDENT || equal(tok->next, "*")))
        error_tok(vm, tok, "unknown type name '%.*s'", tok->len, tok->loc);
    if (counter == 0 && !vm->compiler.in_type_lookahead)
        warn_tok(vm, start, CCCC_WARN_IMPLICIT_INT,
                 "type specifier missing, defaults to 'int'");

    // `COMPLEX + LONG` / `IMAGINARY + LONG` is deferred above so
    // `_Complex long double` parses regardless of specifier order. A bare
    // `_Complex long` / `_Imaginary long` that never reached `double` is
    // GNU's complex-integer extension -- cccc has no complex-integer type,
    // so reject it here rather than let `ty` keep the stale scalar/complex
    // value the last resolved token left. (LONG's carry trick means
    // `long long` clears the LONG bit, so this never fires for `long long`
    // forms, which the switch's own `default` already rejects with `_Complex`.)
    if ((counter & (COMPLEX | IMAGINARY)) && (counter & LONG) &&
        !(counter & DOUBLE))
        error_tok(vm, start, "invalid type");

    if (!spec_attr->in_member_list)
        warn_unused_packed(vm, spec_attr->own_packed);
    if (!attr && type_name_attr.cleanup_fn)
        cleanup_on_type(vm, type_name_attr.cleanup_tok);

    // Among the specifiers, `mode` changes the specified type itself.
    if (spec_attr->mode) {
        ty              = mode_type(vm, ty, spec_attr->mode);
        spec_attr->mode = NULL;
    }
    if (spec_attr->vector_tok) {
        ty = vector_type(vm, ty, spec_attr->vector_bytes,
                         spec_attr->vector_tok);
        spec_attr->vector_tok = NULL;
    }

    if (attr && (attr->is_maybe_unused || attr->is_deprecated)) {
        ty                  = copy_type(vm, ty);
        ty->is_maybe_unused = attr->is_maybe_unused;
        ty->is_deprecated   = attr->is_deprecated;
        type_attrs_mut(vm, ty)->deprecated_msg = attr->deprecated_msg;
    }

    if (is_atomic) {
        ty = copy_type(vm, ty);
        set_atomic(ty);
    }

    if (is_const) {
        ty           = copy_type(vm, ty);
        ty->is_const = true;
    }

    if (is_volatile) {
        ty              = copy_type(vm, ty);
        ty->is_volatile = true;
    }

    if (attr && attr->is_constexpr) {
        ty           = copy_type(vm, ty);
        ty->is_const = true;
    }

    if (attr && attr->is_typedef)
        refuse_alignas(vm, attr, "a typedef");
    if (attr && attr->is_register)
        refuse_alignas(vm, attr, "a register variable");

    *rest = tok;
    return ty;
}

// func-params = ("void" | param ("," param)* ("," "...")?)? ")"
// param       = declspec declarator

Type *func_params(VirtualMachine *vm, Token **rest, Token *tok, Type *ty) {
    if (equal(tok, "void") && equal(tok->next, ")")) {
        *rest = tok->next->next;
        return func_type(vm, ty);
    }

    Type   head        = {};
    Type  *cur         = &head;
    bool   is_variadic = false;
    bool   has_ident_list = false;
    Token *attrs_tok   = NULL;

    // Open a temporary prototype scope so that each parameter is visible to
    // subsequent parameters' VLA size expressions (C99 §6.7.6.3p12).
    // e.g. void f(int n, int a[n]) — 'n' must be in scope when parsing a[n].
    enter_scope(vm);
    vm->compiler.proto_params++;
    // Attribute arguments may name any parameter, so they are parsed once all
    // of them are declared.
    int saved_defer              = vm->compiler.defer_attr_args;
    int saved_type_name          = vm->compiler.in_type_name;
    vm->compiler.defer_attr_args = 1;
    vm->compiler.in_type_name    = 0;
    int param_index              = 0;

    while (!equal(tok, ")")) {
        if (cur != &head) {
            tok = skip(vm, tok, ",");
            if (equal(tok, ")"))
                error_tok(vm, tok, "expected a parameter");
        }

        if (equal(tok, "...")) {
            if (cur == &head && vm->compiler.c_std < CCCC_STD_C23 &&
                !vm->compiler.in_type_lookahead &&
                !vm->compiler.comptime.in_macro_mode) {
                error_tok(vm, tok,
                          "ISO C requires a named parameter before '...'");
            }
            is_variadic = true;
            tok         = tok->next;
            skip(vm, tok, ")");
            break;
        }

        VarAttr attr      = {};
        Token  *param_tok = tok;
        Type   *ty2;
        DeclName dn;
        // An identifier-list entry: `int` until a declaration list types it.
        bool ident_entry = tok->kind == TK_IDENT && !is_typename(vm, tok) &&
                           (equal(tok->next, ",") || equal(tok->next, ")"));
        if (ident_entry) {
            has_ident_list = true;
            dn             = (DeclName){.tok = tok, .pos = tok};
            ty2            = ty_int;
            tok            = tok->next;
        } else {
            ty2 = declspec(vm, &tok, tok, &attr);
            refuse_alignas(vm, &attr, "a parameter");
            if (attr.auto_tok && !attr.is_auto &&
                vm->compiler.c_std >= CCCC_STD_C23)
                error_tok(vm, attr.auto_tok,
                          "invalid storage class for a parameter");
            ty2 = any_declarator(vm, &tok, tok, ty2, &dn, DECL_PARAM);
            warn_unused_packed(vm, dn.own_packed);
        }
        ty2 = apply_var_attrs_to_type(vm, ty2, &attr);
        drop_cleanup_attr(vm, ty2, &attr, dn.tok ? dn.tok : param_tok);
        CustomAttrUse *param_uses = NULL;
        if ((has_unhandled_attrs(attr.custom_attrs) ||
             has_unhandled_attrs(type_attrs(ty2)->custom_attrs)) &&
            !vm->compiler.in_type_lookahead) {
            param_uses = clone_custom_attr_list(vm, attr.custom_attrs);
            append_custom_attr_list(
                &param_uses,
                clone_custom_attr_list(vm, type_attrs(ty2)->custom_attrs));
            if (!attrs_tok)
                attrs_tok = param_uses->tok;
        }

        Token *name = dn.tok;

        CustomAttrUse *array_uses =
            (ty2->kind == TY_ARRAY && !ty2->is_vector) || ty2->kind == TY_VLA
                ? type_attrs(ty2)->custom_attrs
                : NULL;
        Node *array_len = NULL;
        if (ty2->kind == TY_VLA)
            array_len = type_arr(ty2)->vla_len;
        else if (ty2->kind == TY_ARRAY && !ty2->is_vector &&
                 ty2->array_len >= 0)
            array_len = new_num(vm, ty2->array_len, param_tok);
        if (ty2->kind == TY_ARRAY && !ty2->is_vector) {
            // "array of T" is converted to "pointer to T" only in the parameter
            // context. For example, *argv[] is converted to **argv by this.
            // Qualifiers inside [...] apply to the resulting pointer per C99
            // §6.7.6.3p7.
            int  saved_static_min  = type_arr(ty2)->static_min;
            bool saved_is_const    = ty2->is_const;
            bool saved_is_volatile = ty2->is_volatile;
            bool saved_is_restrict = ty2->is_restrict;
            bool saved_is_atomic   = ty2->is_atomic;
            ty2                               = pointer_to(vm, ty2->base);
            type_arr_mut(vm, ty2)->static_min = saved_static_min;
            ty2->is_const                     = saved_is_const;
            ty2->is_volatile                  = saved_is_volatile;
            ty2->is_restrict                  = saved_is_restrict;
            ty2->is_atomic                    = saved_is_atomic;
        } else if (ty2->kind == TY_VLA) {
            // VLA parameters also adjust to pointer-to-element (C99
            // §6.7.6.3p7). Qualifiers from the brackets transfer to the
            // resulting pointer.
            bool saved_is_const    = ty2->is_const;
            bool saved_is_volatile = ty2->is_volatile;
            bool saved_is_restrict = ty2->is_restrict;
            ty2                    = pointer_to(vm, ty2->base);
            ty2->is_const          = saved_is_const;
            ty2->is_volatile       = saved_is_volatile;
            ty2->is_restrict       = saved_is_restrict;
        } else if (ty2->kind == TY_FUNC) {
            // Likewise, a function is converted to a pointer to a function
            // only in the parameter context.
            ty2 = pointer_to(vm, ty2);
        }
        // What described the array describes the pointer it becomes.
        if (array_uses)
            type_attrs_mut(vm, ty2)->custom_attrs = array_uses;
        if (array_len && !vm->compiler.in_type_lookahead) {
            add_type(vm, array_len);
            type_arr_mut(vm, ty2)->param_bound = array_len;
        }

        // Register this parameter in the prototype scope so subsequent
        // parameters can reference it in VLA dimension expressions.
        if (name) {
            if (find_var_in_current_scope(vm, name->loc, name->len))
                error_tok(vm, name, "redefinition of parameter '%.*s'",
                          (int)name->len, name->loc);
            Obj *dummy = arena_alloc(&vm->compiler.parser_arena, sizeof(Obj));
            memset(dummy, 0, sizeof(Obj));
            dummy->ty                                 = ty2;
            dummy->align                              = ty2->align;
            dummy->is_local                           = true;
            dummy->is_proto_param                     = true;
            dummy->offset                             = param_index;
            dummy->name = arena_strndup(vm, name->loc, name->len);
            push_scope(vm, name->loc, name->len)->var = dummy;
        }

        cur = cur->next = copy_type(vm, ty2);
        cur->param_align    = attr.gnu_align > dn.align ? attr.gnu_align
                                                        : dn.align;
        cur->param_name     = dn.tok;
        cur->param_name_pos = dn.pos;
        if (param_uses)
            type_attrs_mut(vm, cur)->custom_attrs = param_uses;
        param_index++;
    }

    for (Type *p = head.next; p; p = p->next)
        resolve_type_attr_args(vm, p);
    resolve_type_attr_args(vm, ty);
    if (!vm->compiler.in_type_lookahead) {
        check_bound_names(vm, head.next);
        cc_check_param_defaults(vm, head.next);
    }
    vm->compiler.defer_attr_args = saved_defer;
    vm->compiler.in_type_name    = saved_type_name;
    vm->compiler.proto_params--;
    leave_scope(vm);

    bool is_unprototyped = false;
    if (cur == &head && !is_variadic) {
        if (vm->compiler.c_std < CCCC_STD_C23) {
            is_unprototyped = !is_variadic;
            is_variadic     = true;
            if (!vm->compiler.in_type_lookahead)
                warn_tok(vm, tok, CCCC_WARN_STRICT_PROTOTYPES,
                         "function declaration is not a prototype");
        }
        // C23: empty () is a prototype accepting no args, identical to (void).
    }

    ty                  = func_type(vm, ty);
    ty->params      = head.next;
    ty->is_variadic     = is_variadic;
    ty->is_unprototyped = is_unprototyped;
    ty->has_ident_list  = has_ident_list;
    if (has_ident_list && !vm->compiler.in_type_lookahead &&
        (equal(tok->next, ";") || equal(tok->next, ",") ||
         equal(tok->next, "=")))
        error_tok(vm, tok->next,
                  "a parameter list without types is only allowed in a "
                  "function definition");
    if (attrs_tok)
        queue_param_attrs(vm, ty, attrs_tok);
    *rest = tok->next;
    return ty;
}

static bool is_restrict_keyword(Token *tok) {
    return equal(tok, "restrict") || equal(tok, "__restrict") ||
           equal(tok, "__restrict__");
}

static void check_element_type(VirtualMachine *vm, Token *tok, Type *ty) {
    // A comptime global's forward declaration can come before its element
    // type is defined.
    if (vm->compiler.in_type_lookahead ||
        (tok->file && !strcmp(tok->file->name, "<inline-macro-gvar>")))
        return;
    if (ty->kind == TY_FUNC)
        error_tok(vm, tok, "array of functions");
    if (type_is_incomplete(ty))
        error_tok(vm, tok, "array has incomplete element type");
    if (ty->kind != TY_VLA && ty->align > 1 && ty->size % ty->align != 0)
        error_tok(vm, tok,
                  "size of array element is not a multiple of its alignment");
}

static Type *type_suffix(VirtualMachine *vm, Token **rest, Token *tok,
                         Type *ty, bool static_object);

// The rest of a declarator after an array's `]`. An attribute before another
// dimension (`a[2] [[x]] [3]`) belongs to the array just read; one after the
// last dimension is left to the caller.
static Type *after_dimension(VirtualMachine *vm, Token **rest, Token *tok,
                             Type *ty, VarAttr *attr) {
    if (equal(tok, "[") && equal(tok->next, "[") &&
        equal(skip_c23_attributes(tok), "[")) {
        tok = c23_attribute_list(vm, tok, NULL, attr);
        if (attr->custom_attrs && vm->compiler.in_type_name)
            error_tok(vm, attr->custom_attrs->tok,
                      "custom attribute '%s' is not valid here",
                      attr->custom_attrs->name);
        if (attr->gnu_align && !vm->compiler.in_type_lookahead)
            warn_tok(vm, tok, CCCC_WARN_ATTRIBUTES,
                     "'aligned' attribute ignored on a type");
    }
    return type_suffix(vm, rest, tok, ty, attr->is_static);
}

// array-dimensions = ("static" | "restrict" | "const" | "volatile" |
// "_Atomic")* const-expr? "]" type-suffix
// A type's size is an int.
static int array_length(VirtualMachine *vm, Token *tok, Node *expr,
                        Type *element) {
    uint64_t len[2];
    Type     wide = {.kind = TY_BITINT, .size = 16, .align = 16,
                     .bit_width = 128};
    eval_wide(vm, expr, &wide, len);
    if (len[1] >> 63 && !expr->ty->is_unsigned)
        error_tok(vm, tok, "array length %lld is negative", (long long)len[0]);
    int size = element->size > 1 ? element->size : 1;
    if (len[1] || len[0] > (uint64_t)(INT_MAX / size))
        error_tok(vm, tok, "array is larger than 2 GiB");
    return (int)len[0];
}

static Type *array_dimensions(VirtualMachine *vm, Token **rest, Token *tok,
                              Type *ty, VarAttr *attr) {
    Token *start      = tok;
    bool saw_static   = false;
    bool saw_const    = false;
    bool saw_volatile = false;
    bool saw_restrict = false;
    bool saw_atomic   = false;
    while (equal(tok, "static") || is_restrict_keyword(tok) ||
           equal(tok, "const") || equal(tok, "volatile") ||
           equal(tok, "_Atomic")) {
        if (equal(tok, "static"))
            saw_static = true;
        if (equal(tok, "const"))
            saw_const = true;
        if (equal(tok, "volatile"))
            saw_volatile = true;
        if (is_restrict_keyword(tok))
            saw_restrict = true;
        if (equal(tok, "_Atomic"))
            saw_atomic = true;
        tok = tok->next;
    }

    // `[*]`: a prototype's unspecified extent (C99 6.7.6.2).
    if (vm->compiler.proto_params && equal(tok, "*") && equal(tok->next, "]")) {
        ty = after_dimension(vm, rest, tok->next->next, ty, attr);
        check_element_type(vm, start, ty);
        return vla_of(vm, ty, NULL);
    }

    if (equal(tok, "]")) {
        ty = after_dimension(vm, rest, tok->next, ty, attr);
        check_element_type(vm, start, ty);
        Type *arr = array_of(vm, ty, -1);
        if (saw_const)
            arr->is_const = true;
        if (saw_volatile)
            arr->is_volatile = true;
        if (saw_restrict)
            arr->is_restrict = true;
        if (saw_atomic)
            arr->is_atomic = true;
        return arr;
    }

    Token *expr_tok = tok;
    Node  *expr     = conditional(vm, &tok, tok);
    // Static locals need constant bounds too. Automatic arrays may be
    // VLAs, so leave their calls for post-parse expansion.
    if (!vm->compiler.current_fn || attr->is_static)
        expr = cc_expand_const_macro_calls(vm, expr);
    tok = skip(vm, tok, "]");
    ty  = after_dimension(vm, rest, tok, ty, attr);
    check_element_type(vm, start, ty);

    if (ty->kind == TY_VLA || !is_const_expr(vm, expr)) {
        if (vm->compiler.c_std < CCCC_STD_C99)
            warn_tok(vm, expr_tok, CCCC_WARN_PEDANTIC,
                     "variable-length arrays are a C99 extension");
        ty              = vla_of(vm, ty, expr);
        type_arr_mut(vm, ty)->vla_len_tok = expr_tok;
        return ty;
    }
    // capture layout provenance from the *unfolded* node before
    // array_of()'s own eval(vm, expr) discards it -- see
    // node_layout_const()'s own comment (parse_analysis.c). Serialization-
    // only: arr->array_len below is still the plain folded int, unchanged.
    Type *layout_ty       = NULL;
    LayoutOp layout_is_align = LAYOUT_SIZEOF;
    node_layout_const(expr, &layout_ty, &layout_is_align);
    Type *arr = array_of(vm, ty, array_length(vm, expr_tok, expr, ty));
    type_arr_mut(vm, arr)->array_len_layout_ty = layout_ty;
    type_arr_mut(vm, arr)->array_len_layout_is_align = layout_is_align;
    if (saw_static)
        type_arr_mut(vm, arr)->static_min = arr->array_len;
    if (saw_const)
        arr->is_const = true;
    if (saw_volatile)
        arr->is_volatile = true;
    if (saw_restrict)
        arr->is_restrict = true;
    if (saw_atomic)
        arr->is_atomic = true;
    return arr;
}

// type-suffix = "(" func-params
//             | "[" array-dimensions
//             | ε
static Type *type_suffix(VirtualMachine *vm, Token **rest, Token *tok,
                         Type *ty, bool static_object) {
    if (equal(tok, "("))
        return func_params(vm, rest, tok->next, ty);

    if (equal(tok, "[") && !equal(tok->next, "[")) {
        VarAttr attr = {.is_static = static_object};
        ty = array_dimensions(vm, rest, tok->next, ty, &attr);
        ty = with_custom_attrs(vm, ty, attr.custom_attrs);
        return apply_var_attrs_to_type(vm, ty, &attr);
    }

    *rest = tok;
    return ty;
}

static bool is_asm_label_tok(Token *tok) {
    return equal(tok, "asm") || equal(tok, "__asm") || equal(tok, "__asm__");
}

Token *asm_label(VirtualMachine *vm, Token *tok, char **label) {
    if (!is_asm_label_tok(tok))
        return tok;

    tok = skip(vm, tok->next, "(");
    if (tok->kind != TK_STR || !tok_lit(tok)->ty || !tok_lit(tok)->ty->base ||
        tok_lit(tok)->ty->base->kind != TY_CHAR)
        error_tok(vm, tok, "expected string literal in asm label");
    if (label)
        *label = arena_strdup(vm, tok_lit(tok)->str);
    return skip(vm, tok->next, ")");
}

// pointers = ("*" ("const" | "volatile" | "restrict" | "_Atomic" |
//                   attribute)*)*
// A GNU cleanup after a `*` is the declared variable's, handed back through
// `cleanup_fn` (NULL for a type-name, where it warns instead).
static Type *pointers(VirtualMachine *vm, Token **rest, Token *tok, Type *ty,
                      Obj **cleanup_fn) {
    // These arguments may name parameters declared further on.
    vm->compiler.defer_attr_args++;
    while (consume(vm, &tok, tok, "*")) {
        ty = pointer_to(vm, ty);

        VarAttr ptr_attr = {};
        tok = attribute_list(vm, tok, ty, cleanup_fn ? &ptr_attr : NULL);
        tok = c23_attribute_list(vm, tok, ty, NULL);
        if (ptr_attr.cleanup_fn)
            *cleanup_fn = ptr_attr.cleanup_fn;

        // Handle const/volatile qualification on the pointer itself
        // Example: "int *const p" makes the pointer const, not the pointee
        // Example: "int *volatile p" makes the pointer volatile
        // `_Atomic (` is the type-specifier form, never a qualifier.
        while (equal(tok, "const") || equal(tok, "volatile") ||
               equal(tok, "restrict") || equal(tok, "__restrict") ||
               equal(tok, "__restrict__") ||
               (equal(tok, "_Atomic") && !equal(tok->next, "("))) {
            if (equal(tok, "const")) {
                ty           = copy_type(vm, ty);
                ty->is_const = true;
            } else if (equal(tok, "_Atomic")) {
                ty            = copy_type(vm, ty);
                ty->is_atomic = true;
            } else if (equal(tok, "volatile")) {
                ty              = copy_type(vm, ty);
                ty->is_volatile = true;
            } else {
                ty              = copy_type(vm, ty);
                ty->is_restrict = true;
            }
            tok = tok->next;
            // GNU attributes may follow a qualifier too.
            tok = attribute_list(vm, tok, ty, cleanup_fn ? &ptr_attr : NULL);
            if (ptr_attr.cleanup_fn)
                *cleanup_fn = ptr_attr.cleanup_fn;
        }
        ignore_linkage(vm, NULL, &ptr_attr, tok, "a pointer");
    }
    vm->compiler.defer_attr_args--;
    *rest = tok;
    return ty;
}

static void inherit_semantic_attrs(VirtualMachine *vm, Type *dst, Type *src);

// Several bundled system headers define an ordinarily-a-variable name as an
// object-like accessor macro that expands to a call:
//   <getopt.h> optarg optind opterr optopt optreset
//   <errno.h>   errno
//   <stdio.h> stdin stdout stderr
// (kept in sync with native_accessor_shims[] in src/core/serialize_shims.c).
// CCCC's preprocessor expands these everywhere the token appears -- including
// in declarator position -- so a parameter, local, or struct member named
// `optind` silently parses as `int (*__cccc_optind_ptr)(void)`, a bogus
// function pointer. This only bites when CCCC compiles code with `-I include`
// and
// __CCCC__ defined (self-hosting): a normal build sees the real system headers.
// Diagnose it here rather than let it become a SIGBUS / "invalid indirect call
// target" at run time. `environ` is deliberately absent: its own bundled-header
// contract (include/unistd.h) documents `extern char **environ;` re-expanding
// into the accessor declaration as a supported spelling.
static bool tok_is_host_accessor_macro_name(Token *tok) {
    if (!tok || tok->kind != TK_IDENT)
        return false;
    static const char *const names[] = {
        "optarg", "optind", "opterr", "optopt", "optreset",
        "errno",  "stdin",  "stdout", "stderr",
    };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if (equal(tok, (char *)names[i]))
            return true;
    return false;
}

// A function attribute on a pointer-to-function declarator describes the
// pointee, which is the type funcall() checks a call through the pointer
// against.
static void forward_fn_attrs_to_pointee(VirtualMachine *vm, Type *ty,
                                        VarAttr *attr) {
    if (ty->kind != TY_PTR || !ty->base || ty->base->kind != TY_FUNC)
        return;
    VarAttr fn = {
        .is_noreturn          = attr->is_noreturn,
        .is_nodiscard         = attr->is_nodiscard,
        .nodiscard_msg        = attr->nodiscard_msg,
        .is_pure              = attr->is_pure,
        .is_func_const        = attr->is_func_const,
        .pure_tok             = attr->pure_tok,
        .attr_error_msg       = attr->attr_error_msg,
        .attr_warning_msg     = attr->attr_warning_msg,
        .attribute_tok        = attr->attribute_tok,
        .format_style         = attr->format_style,
        .format_string_index  = attr->format_string_index,
        .format_fmt_first_arg = attr->format_fmt_first_arg,
        .nonnull_all          = attr->nonnull_all,
        .nonnull_mask         = attr->nonnull_mask,
        .returns_nonnull      = attr->returns_nonnull,
        .is_sentinel          = attr->is_sentinel,
        .sentinel_pos         = attr->sentinel_pos,
        .alloc_size_idx       = attr->alloc_size_idx,
        .alloc_size_idx2      = attr->alloc_size_idx2,
        .is_malloc            = attr->is_malloc,
    };
    ty->base = apply_var_attrs_to_type(vm, ty->base, &fn);
}

// Base types are shared singletons: attributes land on a copy.
Type *with_custom_attrs(VirtualMachine *vm, Type *ty, CustomAttrUse *list) {
    if (!list)
        return ty;
    ty               = copy_type(vm, ty);
    type_attrs_mut(vm, ty)->custom_attrs =
        clone_custom_attr_list(vm, type_attrs(ty)->custom_attrs);
    append_custom_attr_list(&type_attrs_mut(vm, ty)->custom_attrs, list);
    return ty;
}

// Applies attributes that belong to the declared entity.
static Type *apply_declared_attrs(VirtualMachine *vm, Type *ty, VarAttr *attr,
                                  DeclName *dn) {
    dn->is_packed |= attr->is_packed;
    if (attr->own_packed)
        dn->own_packed = attr->own_packed;
    ty = with_custom_attrs(vm, ty, attr->custom_attrs);
    ty = apply_var_attrs_to_type(vm, ty, attr);
    forward_fn_attrs_to_pointee(vm, ty, attr);

    // copy_type() keeps the alignment off a sibling declarator sharing
    // this basety (`int b __attribute__((aligned(16))), c;`).
    if (attr->gnu_align) {
        ty = copy_type(vm, ty);
        if (attr->gnu_align > ty->decl_align)
            ty->decl_align = attr->gnu_align;
        if (attr->gnu_align > dn->align)
            dn->align = attr->gnu_align;
    }
    return ty;
}

// The attribute-lists and asm-label after a declarator. GNU C allows them in
// either order (glibc's __REDIRECT_NTH puts the asm-label first), so loop
// until a pass consumes nothing.
static Type *declarator_suffix(VirtualMachine *vm, Token **rest, Token *tok,
                               Type *ty, bool after_fn_declarator,
                               DeclName *dn) {
    for (;;) {
        Token  *before      = tok;
        VarAttr suffix_attr = {.after_fn_declarator = after_fn_declarator};
        tok                 = attribute_list(vm, tok, NULL, &suffix_attr);
        tok                 = c23_attribute_list(vm, tok, NULL, &suffix_attr);
        ty = apply_declared_attrs(vm, ty, &suffix_attr, dn);

        char *label = NULL;
        tok         = asm_label(vm, tok, &label);
        if (label) {
            ty                                = copy_type(vm, ty);
            type_attrs_mut(vm, ty)->asm_label = label;
        }
        if (tok == before)
            break;
    }
    *rest = tok;
    return ty;
}

// The `)` matches found while scanning one outermost declarator, so each
// nested level finds its own in O(1).
typedef struct {
    HashMap closes; // Token after a `(` -> token after its `)`
    DeclaratorKind kind;
} ParenMemo;

// Whether a parameter list, not a nested declarator, follows the `(` before
// `tok` where a declarator may be nameless: `int(void)`, `int(T)`.
static bool starts_param_list(VirtualMachine *vm, Token *tok) {
    return equal(tok, ")") || equal(tok, "...") ||
           is_typename_ex(vm, tok, false);
}

// The token after the `)` closing a `(` that `tok` follows. Every inner pair
// seen on the way goes into `memo`.
static Token *skip_to_close_paren(VirtualMachine *vm, Token *tok,
                                  ParenMemo *memo) {
    Token *hit = hashmap_get2(&memo->closes, (char *)&tok, sizeof tok);
    if (hit)
        return hit;

    Token **opens = NULL;
    int     depth = 0, cap = 0;
    for (;; tok = tok->next) {
        if (tok->kind == TK_EOF) {
            free(opens);
            error_tok(vm, tok, "expected ')'");
        }
        if (equal(tok, "(")) {
            if (depth == cap) {
                cap   = cap ? cap * 2 : 16;
                opens = realloc(opens, cap * sizeof *opens);
            }
            opens[depth++] = tok->next;
        } else if (equal(tok, ")")) {
            if (depth == 0) {
                free(opens);
                return tok->next;
            }
            Token *open = opens[--depth];
            hashmap_put2(&memo->closes, (char *)&open, sizeof open, tok->next);
        }
    }
}

static Type *with_cleanup(VirtualMachine *vm, Type *ty, Obj *cleanup_fn) {
    if (!cleanup_fn)
        return ty;
    ty             = copy_type(vm, ty);
    type_attrs_mut(vm, ty)->cleanup_fn = cleanup_fn;
    return ty;
}

// declarator = attribute? pointers ("(" ident ")" | "(" declarator ")" | ident)
// type-suffix attribute?
static Type *declarator_memo(VirtualMachine *vm, Token **rest, Token *tok,
                             Type *ty, DeclName *dn, ParenMemo *memo) {
    cc_stack_check(vm, tok);
    if (dn)
        *dn = (DeclName){};
    // Handle __attribute__ before declarator
    VarAttr prefix_attr = {};
    tok                 = attribute_list(vm, tok, NULL, &prefix_attr);
    tok                 = c23_attribute_list(vm, tok, NULL, &prefix_attr);
    ty                  = with_custom_attrs(vm, ty, prefix_attr.custom_attrs);
    // The cleanup belongs to the declared variable, not to the base type that
    // `*`/`[]` wrap (`int a, __attribute__((cleanup(f))) *p;`).
    Obj *cleanup_fn        = prefix_attr.cleanup_fn;
    prefix_attr.cleanup_fn = NULL;
    ty                     = apply_var_attrs_to_type(vm, ty, &prefix_attr);

    ty                     = pointers(vm, &tok, tok, ty, &cleanup_fn);

    // A declarator name that was macro-expanded from a bundled host-accessor
    // macro (`optind`, `errno`, `stdin`, ...) lands here as the `(` of the
    // expansion `(*__cccc_optind_ptr())`, with tok->origin pointing back at the
    // source identifier. Catch it with a clear message instead of silently
    // building a function-pointer declarator that crashes when called.
    if (tok && tok->origin && tok_is_host_accessor_macro_name(tok->origin))
        error_tok(vm, tok->origin,
                  "'%.*s' is defined as a macro by a bundled system header and "
                  "cannot be used as a declarator name; rename this parameter, "
                  "variable, or member",
                  tok->origin->len, tok->origin->loc);

    // Handle block type: int (^name)(params). The ^ marks a block rather than
    // a function pointer, and the declarator inside the parentheses applies to
    // the block type itself: `int (^make(void))(int)` is a function returning
    // a block, `int (^table[3])(int)` an array of blocks. It is skipped once to
    // find the block's own parameter list, then parsed again over the block.
    if (equal(tok, "(") && equal(tok->next, "^")) {
        Token *inner = tok->next->next;
        Token *after = skip_to_close_paren(vm, inner, memo);

        // Now parse the parameter list: (params)
        // This creates the function signature that the block will have
        Type *func_ty = type_suffix(vm, rest, after, ty, false);

        // Create a block type instead of function pointer
        Type *block_ty = block_type(vm, func_ty->return_ty, func_ty->params);
        block_ty->is_variadic     = func_ty->is_variadic;
        block_ty->is_unprototyped = func_ty->is_unprototyped;
        inherit_semantic_attrs(vm, block_ty, ty);

        Token *unused;
        Type  *result = declarator_memo(vm, &unused, inner, block_ty, dn, memo);
        if (cleanup_fn)
            type_attrs_mut(vm, result)->cleanup_fn = cleanup_fn;
        return result;
    }

    if (equal(tok, "(") &&
        !(memo->kind == DECL_PARAM && starts_param_list(vm, tok->next))) {
        Token *start = tok;
        tok          = skip_to_close_paren(vm, start->next, memo);
        bool fn_suffix = equal(tok, "(");
        ty = type_suffix(vm, rest, tok, ty, memo->kind == DECL_STATIC);

        // A C23 attribute directly after the type-suffix appertains to that
        // type, where `aligned` has no effect; the rest of the suffix belongs
        // to the declared entity.
        VarAttr type_attr = {.after_fn_declarator = fn_suffix};
        Token  *after     = c23_attribute_list(vm, *rest, NULL, &type_attr);
        if (type_attr.gnu_align && !vm->compiler.in_type_lookahead)
            warn_tok(vm, *rest, CCCC_WARN_ATTRIBUTES,
                     "'aligned' attribute ignored on a type");
        ty = with_custom_attrs(vm, ty, type_attr.custom_attrs);
        ty = apply_var_attrs_to_type(vm, ty, &type_attr);

        ty                = declarator_memo(vm, &tok, start->next, ty, dn, memo);
        skip(vm, tok, ")");
        DeclName ignored  = {};
        ty = declarator_suffix(vm, rest, after, ty, false, dn ? dn : &ignored);
        return with_cleanup(vm, ty, cleanup_fn);
    }

    Token *name     = NULL;
    Token *name_pos = tok;

    if (tok->kind == TK_IDENT) {
        name = tok;
        tok  = tok->next;
    }

    // `a [[x]] [3]`: directly after the name, for the declared entity.
    VarAttr name_attr = {};
    if (name)
        tok = c23_attribute_list(vm, tok, NULL, &name_attr);

    Type *inner_ty  = ty;
    bool  fn_suffix = equal(tok, "(");
    ty = type_suffix(vm, rest, tok, ty, memo->kind == DECL_STATIC);
    inherit_semantic_attrs(vm, ty, inner_ty);

    // Propagate noreturn from prefix __attribute__ to function type
    if (prefix_attr.is_noreturn && ty->kind == TY_FUNC)
        ty->is_noreturn = true;

    // Propagate nodiscard from prefix [[nodiscard]] to function type
    if (prefix_attr.is_nodiscard && ty->kind == TY_FUNC) {
        ty->is_nodiscard = true;
        if (prefix_attr.nodiscard_msg)
            type_attrs_mut(vm, ty)->nodiscard_msg = prefix_attr.nodiscard_msg;
    }

    DeclName declared = {name, name_pos};
    ty = apply_declared_attrs(vm, ty, &name_attr, &declared);
    ty = declarator_suffix(vm, &tok, *rest, ty, fn_suffix, &declared);
    ty = with_cleanup(vm, ty, cleanup_fn);

    if (dn)
        *dn = declared;
    *rest = tok;
    return ty;
}

static Type *any_declarator(VirtualMachine *vm, Token **rest, Token *tok,
                            Type *ty, DeclName *dn, DeclaratorKind kind) {
    ParenMemo memo   = {.kind = kind};
    Type     *result = declarator_memo(vm, rest, tok, ty, dn, &memo);
    if (!vm->compiler.defer_attr_args)
        resolve_type_attr_args(vm, result);
    hashmap_deinit(&memo.closes);
    return result;
}

Type *declarator(VirtualMachine *vm, Token **rest, Token *tok, Type *ty,
                 DeclName *dn) {
    return any_declarator(vm, rest, tok, ty, dn, DECL_ORDINARY);
}

// An object's attribute arguments may name it (`int *p @bounds(p, p + 4)`), so
// they are queued unparsed until it is in scope.
Type *object_declarator(VirtualMachine *vm, Token **rest, Token *tok,
                        Type *basety, DeclName *dn, const VarAttr *attr) {
    bool defer = !(attr && attr->is_auto);
    DeclaratorKind kind = attr && attr->is_static ? DECL_STATIC : DECL_ORDINARY;
    vm->compiler.defer_attr_args += defer;
    Type *ty = any_declarator(vm, rest, tok, basety, dn, kind);
    vm->compiler.defer_attr_args -= defer;
    // A function's own wait for run_fn_custom_attrs.
    if (ty->kind == TY_FUNC)
        resolve_type_attr_args(vm, ty->return_ty);
    return ty;
}

// abstract-declarator = attribute? pointers ("(" abstract-declarator ")")?
// type-suffix attribute?
static Type *abstract_declarator_memo(VirtualMachine *vm, Token **rest,
                                      Token *tok, Type *ty, ParenMemo *memo) {
    cc_stack_check(vm, tok);
    // Handle __attribute__ before abstract declarator
    VarAttr prefix_attr = {};
    tok                 = attribute_list(vm, tok, NULL, &prefix_attr);
    tok                 = c23_attribute_list(vm, tok, NULL, &prefix_attr);
    if (prefix_attr.cleanup_fn) {
        cleanup_on_type(vm, prefix_attr.cleanup_tok);
        prefix_attr.cleanup_fn = NULL;
    }
    ty = apply_var_attrs_to_type(vm, ty, &prefix_attr);

    ty = pointers(vm, &tok, tok, ty, NULL);

    // Handle block type: int (^)(params) in abstract declarators (for casts)
    if (equal(tok, "(") && equal(tok->next, "^")) {
        tok = tok->next->next; // Skip '(' and '^'
        tok = skip(vm, tok, ")");

        // Parse the parameter list
        Type *func_ty = type_suffix(vm, rest, tok, ty, false);

        // Create a block type
        Type *block_ty = block_type(vm, func_ty->return_ty, func_ty->params);
        block_ty->is_variadic     = func_ty->is_variadic;
        block_ty->is_unprototyped = func_ty->is_unprototyped;
        return block_ty;
    }

    if (equal(tok, "(") && !starts_param_list(vm, tok->next)) {
        Token *start = tok;
        tok          = skip_to_close_paren(vm, start->next, memo);
        ty           = type_suffix(vm, rest, tok, ty, false);
        ty           = abstract_declarator_memo(vm, &tok, start->next, ty, memo);
        if (tok->kind == TK_IDENT)
            error_tok(vm, tok, "a type name cannot contain a name");
        skip(vm, tok, ")");
        return ty;
    }

    return type_suffix(vm, rest, tok, ty, false);
}

Type *abstract_declarator(VirtualMachine *vm, Token **rest, Token *tok,
                          Type *ty) {
    ParenMemo memo   = {};
    Type     *result = abstract_declarator_memo(vm, rest, tok, ty, &memo);
    hashmap_deinit(&memo.closes);
    return result;
}

// An array suffix leaves a following attribute to the caller, which would only
// report a missing `)`.
void reject_type_name_attrs(VirtualMachine *vm, Token *tok) {
    if (!equal(tok, "[") || !equal(tok->next, "["))
        return;
    VarAttr after = {};
    c23_attribute_list(vm, tok, NULL, &after);
    if (after.custom_attrs)
        error_tok(vm, after.custom_attrs->tok,
                  "custom attribute '%s' is not valid here",
                  after.custom_attrs->name);
}

// type-name = declspec abstract-declarator
Type *typename(VirtualMachine *vm, Token **rest, Token *tok) {
    Type *ty = declspec(vm, &tok, tok, NULL);
    vm->compiler.in_type_name++;
    ty = abstract_declarator(vm, rest, tok, ty);
    vm->compiler.in_type_name--;
    reject_type_name_attrs(vm, *rest);
    queue_type_name_attrs(vm, ty);
    return ty;
}

// A type name without a function suffix, so `^double(int n)` leaves the
// parameter list for the caller.
Type *return_typename(VirtualMachine *vm, Token **rest, Token *tok) {
    Type *ty = declspec(vm, &tok, tok, NULL);
    vm->compiler.in_type_name++;
    ty = pointers(vm, rest, tok, ty, NULL);
    vm->compiler.in_type_name--;
    for (Type *t = ty; t->kind == TY_PTR; t = t->base)
        if (has_unhandled_attrs(type_attrs(t)->custom_attrs))
            error_tok(vm, type_attrs(t)->custom_attrs->tok,
                      "custom attribute '%s' is not valid here",
                      type_attrs(t)->custom_attrs->name);
    return ty;
}

bool is_end(Token *tok) {
    return equal(tok, "}") || (equal(tok, ",") && equal(tok->next, "}"));
}

bool consume_end(Token **rest, Token *tok) {
    if (equal(tok, "}")) {
        *rest = tok->next;
        return true;
    }

    if (equal(tok, ",") && equal(tok->next, "}")) {
        *rest = tok->next->next;
        return true;
    }

    return false;
}

static bool same_optional_name(Token *a, Token *b) {
    if (!a || !b)
        return a == b;
    return a->len == b->len && strncmp(a->loc, b->loc, a->len) == 0;
}

static bool same_type_exact(Type *a, Type *b) {
    if (a == b)
        return true;
    if (!a || !b || a->kind != b->kind || a->is_unsigned != b->is_unsigned ||
        a->is_atomic != b->is_atomic || a->is_const != b->is_const ||
        a->is_volatile != b->is_volatile || a->is_restrict != b->is_restrict)
        return false;

    switch (a->kind) {
        case TY_PTR:
            return same_type_exact(a->base, b->base);
        case TY_ARRAY:
            return a->array_len == b->array_len &&
                   same_type_exact(a->base, b->base);
        case TY_FUNC: {
            if (!same_type_exact(a->return_ty, b->return_ty) ||
                a->is_variadic != b->is_variadic)
                return false;
            Type *pa = a->params;
            Type *pb = b->params;
            for (; pa && pb; pa = pa->next, pb = pb->next)
                if (!same_type_exact(pa, pb))
                    return false;
            return !pa && !pb;
        }
        case TY_STRUCT:
        case TY_UNION:
        case TY_ENUM:
            return a == b ||
                   (type_tag_token(a) && type_tag_token(b) &&
                    same_optional_name(type_tag_token(a), type_tag_token(b)));
        case TY_COMPLEX:
            return same_type_exact(a->base, b->base);
        case TY_BITINT:
            return a->bit_width == b->bit_width;
        default:
            return true;
    }
}

static bool same_member_shape(Member *a, Member *b) {
    if (!same_optional_name(a->name, b->name) || a->align != b->align ||
        a->is_bitfield != b->is_bitfield || a->bit_width != b->bit_width ||
        !same_type_exact(a->ty, b->ty))
        return false;
    return true;
}

static bool same_struct_members(Type *a, Type *b) {
    Member *ma = type_agg(a)->members;
    Member *mb = type_agg(b)->members;
    for (; ma && mb; ma = ma->next, mb = mb->next)
        if (!same_member_shape(ma, mb))
            return false;
    return !ma && !mb;
}

static Member *find_union_member_by_name(Type *ty, Member *needle) {
    for (Member *mem = type_agg(ty)->members; mem; mem = mem->next) {
        if (!needle->name || !mem->name) {
            if (needle->name == mem->name)
                return mem;
            continue;
        }
        if (same_optional_name(needle->name, mem->name))
            return mem;
    }
    return NULL;
}

static bool same_union_members(Type *a, Type *b) {
    int count_a = 0;
    int count_b = 0;
    for (Member *ma = type_agg(a)->members; ma; ma = ma->next) {
        count_a++;
        Member *mb = find_union_member_by_name(b, ma);
        if (!mb || !same_member_shape(ma, mb))
            return false;
    }
    for (Member *mb = type_agg(b)->members; mb; mb = mb->next)
        count_b++;
    return count_a == count_b;
}

// `is_large`: `v` holds the bits of a value above LLONG_MAX.
static bool enum_value_fits(int64_t v, bool is_large, Type *t) {
    if (is_large || t->size >= 8)
        return t->size >= 8 &&
               (t->is_unsigned ? is_large || v >= 0 : !is_large);
    int bits = t->size * 8;
    if (t->is_unsigned)
        return v >= 0 && (uint64_t)v < (1ULL << bits);
    return v >= -(int64_t)(1ULL << (bits - 1)) &&
           v < (int64_t)(1ULL << (bits - 1));
}

// C23 6.7.2.2: while the body is open, an enumerator with an initializer is
// `int` when its value fits and otherwise has the initializer's type; one
// without takes the previous enumerator's type, widened if the value no
// longer fits.
static Type *enum_body_type(int64_t v, bool is_large, Type *prev,
                            Type *init_ty) {
    if (init_ty) {
        if (enum_value_fits(v, is_large, ty_int))
            return ty_int;
        if (is_integer(init_ty) && init_ty->size <= 8 &&
            enum_value_fits(v, is_large, init_ty))
            return init_ty;
        return v < 0 && !is_large ? ty_long : ty_ulong;
    }
    Type *t = prev ? prev : ty_int;
    if (enum_value_fits(v, is_large, t))
        return t;
    return t->is_unsigned || is_large ? ty_ulong : ty_long;
}

static EnumConstant *find_enum_constant(Type *ty, char *name) {
    for (EnumConstant *ec = type_agg(ty)->enum_constants; ec; ec = ec->next)
        if (!strcmp(ec->name, name))
            return ec;
    return NULL;
}

static bool same_enum_constants(Type *a, Type *b) {
    int count_a = 0;
    int count_b = 0;
    for (EnumConstant *ea = type_agg(a)->enum_constants; ea; ea = ea->next) {
        count_a++;
        EnumConstant *eb = find_enum_constant(b, ea->name);
        if (!eb || eb->value != ea->value)
            return false;
    }
    for (EnumConstant *eb = type_agg(b)->enum_constants; eb; eb = eb->next)
        count_b++;
    return count_a == count_b;
}

static bool compatible_tag_redeclaration(Type *old, Type *new) {
    if (!old || !new || old->kind != new->kind)
        return false;
    if (old->kind == TY_ENUM) {
        if (!same_type_exact(type_agg(old)->enum_base_type,
                             type_agg(new)->enum_base_type))
            return false;
        return same_enum_constants(old, new);
    }
    if (old->kind == TY_STRUCT)
        return same_struct_members(old, new);
    if (old->kind == TY_UNION)
        return same_union_members(old, new);
    return false;
}

static Type *install_tag_definition(VirtualMachine *vm, Token *tag, Type *ty,
                                    char *kind_name) {
    if (!tag)
        return ty;

    Type *existing = find_tag_in_current_scope(vm, tag);
    if (!existing) {
        push_tag_scope(vm, tag, ty);
        // this call site is only reached from struct_decl/union_decl/
        // enum_specifier's `{ ... }` (definition) path -- a bare forward
        // reference (`struct Foo;`) never calls install_tag_definition at
        // all (see struct_union_decl/enum_specifier's own push_tag_scope
        // calls). Mark the record push_tag_scope just created as a real
        // definition so serialize_type.c's find_tag_name_for_provenance() can
        // prefer it over an unrelated forward declaration recorded later.
        mark_last_type_name_as_definition(vm, ty);
        return ty;
    }

    if (existing->kind != ty->kind)
        error_tok(vm, tag, "tag redeclared as different kind");

    if (existing->size < 0 ||
        (existing->kind == TY_ENUM && !type_agg(existing)->enum_constants &&
         type_agg(ty)->enum_constants)) {
        *existing = *ty;
        // completing a forward-declared tag (e.g. `typedef struct
        // Alpha Alpha;` in a header, `struct Alpha { ... };` in the primary
        // file) must re-record the tag with the *definition's* declaration
        // token. The forward declaration's record -- created by
        // push_tag_scope with the header token -- has from_include true, so
        // serialize_type.c's filter (serialize_type_defs_for_owner) would
        // suppress the standalone definition from -m/a native build output on the
        // assumption the re-emitted #include supplies the header. Provenance
        // belongs to the definition, not the first mention (the same rule
        // Type.struct_tag was added for in).
        record_type_name(vm, existing, tag->loc, tag->len, true, tag);
        mark_last_type_name_as_definition(vm, existing);
        return existing;
    }

    if (vm->compiler.c_std < CCCC_STD_C23)
        error_tok(vm, tag, "redefinition of %s '%.*s'", kind_name, tag->len,
                  tag->loc);

    if (!compatible_tag_redeclaration(existing, ty))
        error_tok(vm, tag, "incompatible redeclaration of %s '%.*s'", kind_name,
                  tag->len, tag->loc);

    return existing;
}

// A file-scope call that ran before the parse spliced this file's declarations
// in, so an aggregate it declared is a Type of its own. The parse of the same
// declaration (the same `{` token) installs that Type instead of a second one,
// so an instance the call made over it is the file's own.
static Type *spliced_aggregate(VirtualMachine *vm, Token *body, TypeKind kind) {
    if (!body || vm->compiler.comptime.in_index_splice || vm->compiler.comptime.in_macro_mode ||
        !vm->compiler.spliced_aggs.capacity)
        return NULL;
    Type *ty = hashmap_get_int(&vm->compiler.spliced_aggs, (long long)body);
    return ty && ty->kind == kind && ty->size >= 0 ? ty : NULL;
}

// Installs the spliced Type as the tag before the members are parsed, so a
// member that points back at the tag points at it.
static void install_spliced_tag(VirtualMachine *vm, Token *body, Token *tag,
                                TypeKind kind) {
    Type *spliced = spliced_aggregate(vm, body, kind);
    if (!spliced || !tag || find_tag_in_current_scope(vm, tag))
        return;
    push_tag_scope(vm, tag, spliced);
    mark_last_type_name_as_definition(vm, spliced);
}

static Type *install_body_tag(VirtualMachine *vm, Token *body, Token *tag,
                              Type *ty, char *kind_name) {
    Type *spliced = spliced_aggregate(vm, body, ty->kind);
    if (spliced && !types_same_layout(spliced, ty))
        spliced = NULL;
    Type *in_scope = tag ? find_tag_in_current_scope(vm, tag) : NULL;
    Type *result =
        spliced && in_scope == spliced
            ? spliced
            : install_tag_definition(
                  vm, tag, spliced && !in_scope ? spliced : ty, kind_name);
    complete_type_copies(vm, result);
    // What the body queued is about the type that was installed.
    for (PendingStruct *p = vm->compiler.pending_structs; p; p = p->next)
        if (p->owner == ty)
            p->owner = result;
    for (PendingAttrs *p = vm->compiler.pending_attrs; p; p = p->next)
        if (p->owner == ty)
            p->owner = result;
    if (body && body->origin && vm->compiler.comptime.in_index_splice)
        hashmap_put_int(&vm->compiler.spliced_aggs, (long long)body->origin,
                        result);
    return result;
}

static bool enumerator_fits(Type *base, int64_t val, bool is_large) {
    bool is_unsigned = base->is_unsigned || base->kind == TY_BOOL;
    int  bits        = integer_width(base);
    if (is_large)
        return is_unsigned && bits == 64;
    if (is_unsigned)
        return val >= 0 && (bits >= 63 || !(val >> bits));
    return bits >= 64 || (val >= -(1LL << (bits - 1)) &&
                          val < (1LL << (bits - 1)));
}

// enum-specifier = ident? (":" typename)? "{" enum-list? "}"
//                | ident (":" typename)?
//
// enum-list      = ident ("=" num)? ("," ident ("=" num)?)* ","?
//
// C23: optional ": integer-type" specifies the underlying type.
// C23: "enum tag : underlying-type ;" is a forward declaration (complete type).
static void mark_block_scope(VirtualMachine *vm, Type *ty) {
    Scope *file_scope = vm->compiler.comptime.in_macro_mode
                            ? vm->compiler.comptime.macro_file_scope
                            : vm->compiler.runtime_file_scope;
    if (!vm->compiler.scope->next || vm->compiler.scope == file_scope)
        return;
    TypeAgg *agg     = type_agg_mut(vm, ty);
    agg->block_scope = true;
    if (!agg->scope_fn) {
        Obj *fn = vm->compiler.current_fn;
        while (fn && fn->is_block)
            fn = obj_fn(fn)->parent_fn;
        agg->scope_fn = fn;
    }
}

static Type *enum_specifier(VirtualMachine *vm, Token **rest, Token *tok,
                            VarAttr *lead, bool *defined) {
    Type *ty = enum_type(vm);

    tok      = attribute_list(vm, tok, ty, NULL);
    tok      = c23_attribute_list(vm, tok, ty, NULL);

    // Read a tag.
    Token *tag = NULL;
    if (tok->kind == TK_IDENT) {
        tag          = tok;
        type_agg_mut(vm, ty)->enum_tag = tag;
        tok          = tok->next;
    }

    // C23: optional underlying type `: integer-type`.
    bool parse_enum_base = equal(tok, ":");
    // inside a _Generic association the `:` after a bare `enum Tag`
    // is the association colon, not an underlying-type introducer -- an
    // enum *reference* may not restate its underlying type there (gcc/clang:
    // "'enum' underlying type may not be specified here"). A braced
    // *definition* (`enum Tag : T { ... }`) is still fine -- the `{`
    // disambiguates. Distinguish by scanning past the prospective base type
    // for a `{` (definition, keep parsing the base) vs a `:` or association
    // terminator (reference -- leave the colon for the association parse; a
    // second `:` is the diagnosed error).
    if (parse_enum_base && vm->compiler.in_generic_assoc) {
        if (!is_typename(vm, tok->next)) {
            // bare `enum Tag :` -- the colon is the association's; leave it
            // unconsumed. (A value expression can never start with a
            // typename token, so this can't misfire on `enum G: (expr)`.)
            parse_enum_base = false;
        } else {
            Token *scan = tok->next;
            while (scan && !equal(scan, "{") && !equal(scan, ":") &&
                   !equal(scan, ";") && !equal(scan, ")") && !equal(scan, ","))
                scan = scan->next;
            if (!scan || !equal(scan, "{")) {
                if (scan && equal(scan, ":"))
                    error_tok(
                        vm, tok,
                        "'enum' underlying type may not be specified here");
                parse_enum_base = false;
            }
        }
    }
    if (parse_enum_base) {
        tok             = tok->next;
        Token *base_tok = tok;
        Type  *base_ty  = typename(vm, &tok, tok);
        if (!is_integer(base_ty) || base_ty->kind == TY_ENUM)
            error_tok(vm, base_tok,
                      "enum underlying type must be an integer type");
        type_agg_mut(vm, ty)->enum_base_type = base_ty;
        ty->size           = base_ty->size;
        ty->align          = base_ty->align;
        ty->is_unsigned    = base_ty->is_unsigned || base_ty->kind == TY_BOOL;
    }

    if (tag && !equal(tok, "{")) {
        Type *existing = find_tag(vm, tag);
        if (existing) {
            if (existing->kind != TY_ENUM)
                error_tok(vm, tag, "not an enum tag");
            if (existing->is_deprecated)
                warn_deprecated_use(vm, tag, get_ident(vm, tag),
                                    type_attrs(existing)->deprecated_msg);
            *rest = tok;
            return existing->is_deprecated
                       ? type_after_deprecated_use(vm, existing)
                       : existing;
        }
        // Forward declaration requires an underlying type (C23 §6.7.2.2)
        if (!type_agg(ty)->enum_base_type)
            error_tok(vm, tag,
                      "enum forward declaration requires an underlying type");
        mark_block_scope(vm, ty);
        push_tag_scope(vm, tag, ty);
        *rest = tok;
        return ty;
    }

    Type *existing_tag = tag ? find_tag_in_current_scope(vm, tag) : NULL;
    if (existing_tag && existing_tag->kind != TY_ENUM)
        error_tok(vm, tag, "not an enum tag");

    Token *body = tok;
    tok         = skip(vm, tok, "{");
    *defined    = true;
    take_lead_attrs(ty, lead);
    mark_block_scope(vm, ty);
    type_agg_mut(vm, ty)->enum_in_body = true;

    // Read an enum-list.
    int                  i         = 0;
    int64_t              val       = 0;
    struct EnumConstant *enum_tail = NULL;
    // widest/narrowest enumerator values seen, used below to select
    // ty's underlying type when the enum has no C23 `: type` of its own.
    int64_t  min_val    = 0;
    uint64_t max_uval   = 0;
    bool     any_neg    = false;
    bool     is_large   = false; // `val` is above LLONG_MAX
    bool     first_enum = true;
    // the previous iteration's own VarScope (NULL before the first,
    // and for a duplicate re-declaration that reused an existing one) --
    // kept around so an auto-incrementing enumerator that turns out to
    // depend on the previous one's value can retroactively clear that
    // previous one's layout provenance too, see the had_eq check below.
    VarScope *prev_sc = NULL;
    while (!consume_end(rest, tok)) {
        if (i++ > 0)
            tok = skip(vm, tok, ",");

        char  *name       = get_ident(vm, tok);
        int    name_len   = tok->len;
        Token *name_tok   = tok;
        tok               = tok->next;

        VarAttr enum_attr = {};
        tok               = attribute_list(vm, tok, NULL, &enum_attr);
        tok               = c23_attribute_list(vm, tok, NULL, &enum_attr);

        // reset every iteration -- an enumerator with no `= expr`
        // (auto-incrementing off the previous `val`) never carries layout
        // provenance of its own, regardless of what the previous
        // enumerator's `=` may have set.
        bool  had_eq              = equal(tok, "=");
        Type *val_layout_ty       = NULL;
        LayoutOp val_layout_is_align = LAYOUT_SIZEOF;
        Type *init_ty = NULL;
        bool  is_wide = false;
        if (had_eq) {
            Node *init;
            const_expr_typed(vm, &tok, tok->next, &val_layout_ty,
                             &val_layout_is_align, &init);
            is_wide = !eval_int64(vm, init, &val, &is_large);
            init_ty = init->ty;
        } else if (!first_enum) {
            is_wide  = is_large && val == -1;
            is_large = is_large || val == INT64_MAX;
            val      = (int64_t)((uint64_t)val + 1);
        }
        Type *base = type_agg(ty)->enum_base_type;
        if ((base && base->size > 8) ? is_wide || is_large : !base && is_wide)
            error_tok(vm, name_tok,
                      "value of enumerator '%s' needs more than 64 bits", name);
        if (base && base->size <= 8 &&
            (is_wide || !enumerator_fits(base, val, is_large)))
            error_tok(vm, name_tok,
                      "value of enumerator '%s' does not fit in '%s'", name,
                      cc_type_spelling(vm, base));
        Type *body_ty =
            base
                ? NULL
                : enum_body_type(val, is_large,
                                 enum_tail ? enum_tail->body_ty : NULL,
                                 init_ty);

        // this enumerator has no `=` of its own, so its value is
        // CCCC's own folded `<previous val> + 1` -- if the *previous*
        // enumerator was slated to re-materialize as sizeof/_Alignof, its
        // host-time value would then disagree with this one's still-folded
        // successor (`enum { N = sizeof(struct statfs), M };` -- M stays a
        // plain literal derived from the GUEST's sizeof, but N would print
        // the HOST's real sizeof, so `M == N + 1` could go false). Not a
        // hypothetical: caught by this exact repro during implementation.
        // Clear the previous one's provenance instead of re-materializing
        // it, the same "leave the inconsistent case folded" rule array
        // dimensions apply to an initialized global (see
        // SerializeContext.allow_layout_dims's own comment) -- both the
        // EnumConstant (the body) and its VarScope (every USE) must agree.
        if (!had_eq && enum_tail && enum_tail->layout_ty) {
            enum_tail->layout_ty       = NULL;
            enum_tail->layout_is_align = LAYOUT_SIZEOF;
            if (prev_sc) {
                prev_sc->enum_layout_ty       = NULL;
                prev_sc->enum_layout_is_align = LAYOUT_SIZEOF;
            }
        }

        bool      duplicate_from_same_enum = false;
        VarScope *old_sc = find_var_in_declaring_scope(vm, name, name_len);
        if (old_sc && old_sc->enum_ty) {
            EnumConstant *old_ec =
                existing_tag ? find_enum_constant(existing_tag, name) : NULL;
            duplicate_from_same_enum = old_ec && old_ec->value == val &&
                                       old_sc->enum_ty == existing_tag;
            if (!duplicate_from_same_enum)
                error_tok(vm, tok, "redeclaration of enumerator '%s'", name);
        }

        if (old_sc && !old_sc->enum_ty &&
            !(old_sc->var && old_sc->var->is_hidden_builtin) &&
            !(vm->compiler.allow_fn_redefinition && !vm->compiler.current_fn))
            error_tok(vm, tok, "'%s' redeclared as a different kind of symbol",
                      name);

        VarScope *this_sc = old_sc;
        if (!duplicate_from_same_enum) {
            VarScope *sc             = push_scope(vm, name, name_len);
            sc->enum_ty              = ty;
            sc->enum_val             = val;
            sc->tok                  = name_tok;
            sc->enum_layout_ty       = val_layout_ty;
            sc->enum_layout_is_align = val_layout_is_align;
            sc->is_deprecated        = enum_attr.is_deprecated;
            sc->deprecated_msg       = enum_attr.deprecated_msg;
            this_sc                  = sc;
        }
        prev_sc = this_sc;

        // Store enum constant in Type structure for code emission
        struct EnumConstant *ec = arena_alloc(&vm->compiler.parser_arena,
                                              sizeof(struct EnumConstant));
        memset(ec, 0, sizeof(struct EnumConstant));
        ec->name            = name;
        ec->value           = val;
        ec->layout_ty       = val_layout_ty;
        ec->layout_is_align = val_layout_is_align;
        ec->body_ty         = body_ty;
        ec->next            = NULL;

        if (enum_tail) {
            enum_tail->next = ec;
        } else {
            type_agg_mut(vm, ty)->enum_constants = ec;
        }
        enum_tail = ec;

        // track this enumerator's value for underlying-type
        // selection below, regardless of whether it came from `=` or
        // auto-increment -- an auto-incremented value can itself overflow
        // int32 (`enum { A = 0xFFFFFFFF, B };`).
        if (!is_large && (first_enum || val < min_val))
            min_val = val;
        if (val < 0 && !is_large)
            any_neg = true;
        else if (first_enum || (uint64_t)val > max_uval)
            max_uval = (uint64_t)val;
        first_enum = false;
        if (!base && any_neg && max_uval > INT64_MAX)
            error_tok(vm, name_tok,
                      "no integer type holds every enumerator of this enum");
    }

    *rest = attribute_list(vm, *rest, ty, NULL);
    *rest =
        c23_attribute_list_ex(vm, *rest, ty, NULL, /*allow_ty_align=*/false);

    type_agg_mut(vm, ty)->enum_in_body = false;
    for (EnumConstant *ec = type_agg(ty)->enum_constants; ec; ec = ec->next)
        ec->body_ty = NULL;

    // select the underlying type from the enumerator values
    // actually seen, matching gcc-16/clang -- C23 6.7.2.2 requires the type
    // be able to represent every enumerator, and both reference compilers
    // widen past `int` for this as an extension predating C23. Only when the
    // enum has no explicit `enum E : type` of its own (ty->enum_base_type
    // set above, which must keep winning unconditionally).
    //
    // an all-non-negative enum that fits `int` is `unsigned int` on
    // gcc-16/clang too -- verified directly, not just the >INT32_MAX case
    // already handled. C17/C23 6.7.2.2p3 still gives each *enumerator
    // identifier* type `int` even when the enum's own compatible type is
    // `unsigned int` (unlike a fixed `: type` base, which the enumerators
    // take on too) -- ty->enum_members_are_int records that split so the
    // enumerator-use site (parse_postfix.c) can type references `int` while
    // this Type itself is unsigned. Verified: `enum G { G1 = 1 };
    // (enum G)-1 < 0` is false and `-1 < G1` is true on both gcc-16 and
    // clang, `-std=c17` and `-std=c23` alike.
    // A definition following a forward declaration with a fixed type must
    // repeat it (C23 6.7.2.2p4); the existing base is kept either way so
    // `install_tag_definition`'s wholesale `*existing = *ty` overwrite below
    // cannot drop it.
    if (existing_tag && type_agg(existing_tag)->enum_base_type) {
        if (!type_agg(ty)->enum_base_type && tag)
            error_tok(vm, tag,
                      "enum '%.*s' was declared with a fixed underlying type; "
                      "its definition must repeat it",
                      (int)tag->len, tag->loc);
        type_agg_mut(vm, ty)->enum_base_type =
            type_agg(existing_tag)->enum_base_type;
        ty->size        = type_agg(existing_tag)->enum_base_type->size;
        ty->align       = type_agg(existing_tag)->enum_base_type->align;
        ty->is_unsigned = type_agg(existing_tag)->enum_base_type->is_unsigned;
    } else if (!type_agg(ty)->enum_base_type && !first_enum && ty->is_packed) {
        // Smallest integer type holding every enumerator, as gcc/clang do.
        int size = 8;
        if (any_neg) {
            if (min_val >= INT8_MIN && max_uval <= INT8_MAX)
                size = 1;
            else if (min_val >= INT16_MIN && max_uval <= INT16_MAX)
                size = 2;
            else if (min_val >= INT32_MIN && max_uval <= INT32_MAX)
                size = 4;
        } else if (max_uval <= UINT8_MAX) {
            size = 1;
        } else if (max_uval <= UINT16_MAX) {
            size = 2;
        } else if (max_uval <= UINT32_MAX) {
            size = 4;
        }
        ty->size        = size;
        ty->align       = size;
        ty->is_unsigned = !any_neg;
        ty->enum_members_are_int =
            min_val >= INT32_MIN && max_uval <= INT32_MAX;
    } else if (!type_agg(ty)->enum_base_type && !first_enum) {
        if (any_neg) {
            // Signed: needs to hold min_val and max_uval both.
            if (min_val >= INT32_MIN && max_uval <= INT32_MAX) {
                // int -- ty already defaults to this (4/4, signed).
            } else {
                ty->size  = 8;
                ty->align = 8;
            }
        } else if (max_uval > UINT32_MAX) {
            ty->size        = 8;
            ty->align       = 8;
            ty->is_unsigned = true;
        } else {
            // Non-negative and fits `int` (<= INT32_MAX) or `unsigned int`
            // (<= UINT32_MAX) either way -- both stay 4/4 unsigned;
            // fix is folding the <= INT32_MAX case into this arm instead of
            // leaving it plain signed `int`.
            ty->is_unsigned = true;
            if (max_uval <= INT32_MAX)
                ty->enum_members_are_int = true;
        }
    }

    return install_body_tag(vm, body, tag, ty, "enum");
}

// An attribute describes the object it was declared on, not one that takes its
// type from an expression.
static Type *without_pointer_attrs(VirtualMachine *vm, Type *ty) {
    if (ty->kind != TY_PTR)
        return ty;
    Type *base = without_pointer_attrs(vm, ty->base);
    if (base == ty->base && !type_attrs(ty)->custom_attrs)
        return ty;
    ty       = copy_type(vm, ty);
    ty->base = base;
    if (type_attrs(ty)->custom_attrs)
        type_attrs_mut(vm, ty)->custom_attrs = NULL;
    return ty;
}

// typeof-specifier = "(" (expr | typename) ")"
static Type *typeof_specifier(VirtualMachine *vm, Token **rest, Token *tok) {
    Token *start = tok;
    tok          = skip(vm, tok, "(");

    Type *ty;
    if (is_typename(vm, tok) && !cc_is_construction(vm, tok)) {
        ty = typename(vm, &tok, tok);
    } else {
        vm->compiler.unevaluated++;
        Node *node = expr(vm, &tok, tok);
        add_type(vm, node);
        vm->compiler.unevaluated--;
        cc_reject_dependent(vm, node);
        cc_reject_bitfield_operand(vm, start, node, "typeof");
        ty = without_pointer_attrs(vm, undecayed_type(node));
    }
    *rest = skip(vm, tok, ")");
    return ty;
}

// typeof_unqual - C23 version of typeof that removes qualifiers
static Type *typeof_unqual_specifier(VirtualMachine *vm, Token **rest,
                                     Token *tok) {
    Type *ty = typeof_specifier(vm, rest, tok);
    // Copy the type to avoid mutating the original
    ty = copy_type(vm, ty);
    ty->is_const    = false;
    ty->is_volatile = false;
    ty->is_restrict = false;
    clear_atomic(ty);
    return ty;
}

// C23 auto type inference: given an initializer expression type, return the
// deduced type (array-to-pointer decay, function-to-pointer decay already done
// by add_type for ND_VAR, then strip top-level qualifiers like typeof_unqual).
Type *auto_deduced_type(VirtualMachine *vm, Type *ty) {
    if (ty->kind == TY_ARRAY && !ty->is_vector)
        ty = pointer_to(vm, ty->base);
    return without_pointer_attrs(vm, unqualified(vm, ty));
}

// Puts the declaration's own const/volatile (`const auto`, `auto *const`, the
// const `constexpr` implies) back on the deduced type, level by level.
static Type *auto_requalify(VirtualMachine *vm, Type *decl, Type *deduced) {
    Type *out = deduced;
    if (decl->kind == TY_PTR && deduced->kind == TY_PTR) {
        Type *inner = auto_requalify(vm, decl->base, deduced->base);
        if (inner != deduced->base) {
            out       = copy_type(vm, deduced);
            out->base = inner;
        }
    }
    if ((decl->is_const && !out->is_const) ||
        (decl->is_volatile && !out->is_volatile)) {
        if (out == deduced)
            out = copy_type(vm, deduced);
        out->is_const |= decl->is_const;
        out->is_volatile |= decl->is_volatile;
    }
    return out;
}

// The deduced type of an `auto` declarator, carrying the variable-level
// attributes parsed onto its declarator (`decl`) the way they ride on a
// declared type.
Type *auto_declared_type(VirtualMachine *vm, Type *decl, Type *deduced) {
    deduced = auto_requalify(vm, decl, deduced);
    if (!decl->is_maybe_unused && !decl->is_deprecated && !decl->decl_align &&
        !type_attrs(decl)->cleanup_fn && !type_attrs(decl)->custom_attrs &&
        !type_attrs(decl)->asm_label)
        return deduced;
    deduced                 = copy_type(vm, deduced);
    deduced->is_maybe_unused = decl->is_maybe_unused;
    deduced->is_deprecated  = decl->is_deprecated;
    type_attrs_mut(vm, deduced)->deprecated_msg =
        type_attrs(decl)->deprecated_msg;
    deduced->decl_align     = decl->decl_align;
    type_attrs_mut(vm, deduced)->cleanup_fn   = type_attrs(decl)->cleanup_fn;
    type_attrs_mut(vm, deduced)->custom_attrs = type_attrs(decl)->custom_attrs;
    type_attrs_mut(vm, deduced)->asm_label    = type_attrs(decl)->asm_label;
    return deduced;
}

// Walk the declarator result type down to the TY_AUTO sentinel counting TY_PTR
// hops.  Returns the depth (0 for plain `auto x`), or -1 if a non-PTR type
// other than TY_AUTO is encountered (e.g. array declarator). Matches on kind:
// a declarator attribute copy_type()s the sentinel.
int count_auto_ptr_depth(Type *ty) {
    int depth = 0;
    while (ty->kind != TY_AUTO) {
        if (ty->kind != TY_PTR)
            return -1;
        depth++;
        ty = ty->base;
    }
    return depth;
}

// Validates an inferred (`auto`/`__auto_type`) declarator and returns its
// pointer depth. The standard leaves a pointer declarator and several
// declarators undefined; both are accepted, each declarator inferring its own
// type. gcc rejects them, so -Wauto-declarator flags them.
int check_auto_declarator(VirtualMachine *vm, VarAttr *attr, Type *ty,
                          Token *name, bool is_extra_declarator) {
    const char *spelling = attr->is_gnu_auto_type ? "__auto_type" : "auto";
    int         depth    = count_auto_ptr_depth(ty);
    if (depth < 0)
        error_tok(vm, name, "cannot use '%s' with array or function declarator",
                  spelling);
    if (is_extra_declarator)
        warn_tok(vm, name, CCCC_WARN_AUTO_DECLARATOR,
                 "'%s' may only be used with a single declarator in gcc",
                 spelling);
    if (depth > 0)
        warn_tok(vm, name, CCCC_WARN_AUTO_DECLARATOR,
                 attr->is_gnu_auto_type
                     ? "'__auto_type' requires a plain identifier as "
                       "declarator in gcc"
                     : "'auto' requires a plain identifier, possibly with "
                       "attributes, as declarator in gcc");
    return depth;
}

// Every declarator of one declaration must infer the same type for `auto`,
// the declarator's own pointers aside.
void check_auto_same_type(VirtualMachine *vm, VarAttr *attr, Type **first,
                          Type *deduced, int depth, Token *name) {
    for (int i = 0; i < depth; i++)
        deduced = deduced->base;
    if (!*first)
        *first = deduced;
    else if (!is_compatible_qualified_strict(*first, deduced))
        error_tok(vm, name,
                  "'%s' infers a different type here than for an earlier "
                  "declarator",
                  attr->is_gnu_auto_type ? "__auto_type" : "auto");
}

// Count how many TY_PTR layers are at the top of a type.
int count_ptr_depth(Type *ty) {
    int depth = 0;
    while (ty->kind == TY_PTR) {
        depth++;
        ty = ty->base;
    }
    return depth;
}

// Get size for a type (no adjustment needed - types are already correct)
int get_vm_size(Type *ty) {
    return ty->size;
}

// C17 6.7.5p4: _Alignas cannot reduce alignment, as gcc and clang.
static void check_alignas_request(VirtualMachine *vm, Token *tok, Type *ty,
                                  VarAttr *attr) {
    if (attr->align < type_alignof(ty))
        error_tok(vm, tok,
                  "requested alignment is less than minimum alignment "
                  "of %d for type",
                  ty->align);
}

// the *explicit* alignment a single declarator requests, or 0 if it
// carries no alignment attribute at all. This is effective_decl_align()
// below minus the "fall back to the type's own natural alignment" step --
// splitting it out lets callers (struct/union layout, under `packed`) tell
// an explicit request apart from a member's ordinary natural alignment,
// which `effective_decl_align()` alone can't do: an explicit `aligned(4)`
// on an `int` resolves to the same value (4) as no request at all, but GCC
// still honors the explicit one under `packed` (verified against gcc-16)
// while the implicit one is exactly what `packed` suppresses.
//
// `attr->align` (an _Alignas *assignment*) can request less than the type's
// natural alignment; C17 6.7.5p4 forbids that outright ("cannot reduce
// alignment"), matching gcc/clang, so it's rejected here via error_tok
// rather than silently accepted the way originally left it.
int explicit_decl_align(VirtualMachine *vm, Token *tok, Type *ty,
                        VarAttr *attr) {
    int align = 0;
    if (attr && attr->align) {
        check_alignas_request(vm, tok, ty, attr);
        align = attr->align;
    }
    if (attr && attr->gnu_align > align)
        align = attr->gnu_align;
    if (ty->decl_align > align)
        align = ty->decl_align;
    return align;
}

// What aligned(N) on a variable's declaration requests, 0 if it has none. The
// GNU attribute may sit among the specifiers or after the declarator
// (`suffix`); the largest request wins, and _Alignas only raises.
int var_align_request(VirtualMachine *vm, Token *tok, Type *ty, VarAttr *attr,
                      int suffix) {
    int gnu = attr ? attr->gnu_align : 0;
    if (suffix > gnu)
        gnu = suffix;
    if (!gnu)
        return 0;
    if (attr && attr->align) {
        check_alignas_request(vm, tok, ty, attr);
        if (attr->align > gnu)
            gnu = attr->align;
    }
    return gnu;
}

// A variable's alignment. aligned(N) on the variable sets it outright, lowering
// it as well as raising it.
void set_var_align(VirtualMachine *vm, Obj *var, Token *tok, Type *ty,
                   VarAttr *attr, int suffix) {
    int request = var_align_request(vm, tok, ty, attr, suffix);
    if (!request) {
        var->align = effective_decl_align(vm, tok, ty, attr);
        return;
    }
    var->align     = request;
    var->align_set = true;
}

// resolve the alignment a single declarator actually requests, once
// _Alignas (declspec, `attr->align`), GNU aligned(N) (declspec
// `attr->gnu_align`, or declarator-suffix `ty->decl_align`) have all been
// parsed. `ty->align` itself -- the type's own natural alignment -- is
// deliberately left out of explicit_decl_align()'s max() by name only to
// make the base term explicit; it's exactly what `attr->align ? ... :
// mem->ty->align` already fell back to before, so behavior for a
// declarator carrying no attribute at all is unchanged.
int effective_decl_align(VirtualMachine *vm, Token *tok, Type *ty,
                         VarAttr *attr) {
    int explicit_align = explicit_decl_align(vm, tok, ty, attr);
    return explicit_align > ty->align ? explicit_align : ty->align;
}

// clang packs a member for `packed struct {...};` and `int *packed p`; gcc does
// not. The layout is the system compiler's.
#ifdef __APPLE__
#define PACKS_LIKE_CLANG true
#else
#define PACKS_LIKE_CLANG false
#endif

// The alignment written on the member itself, and the one it gets unless it or
// its struct is packed. An alignment its typedef carries is not the member's.
static void set_member_align(VirtualMachine *vm, Member *mem, Token *tok,
                             Type *basety, VarAttr *attr, int suffix) {
    int align = explicit_decl_align(vm, tok, mem->ty, attr);
    int own   = suffix > attr->gnu_align ? suffix : attr->gnu_align;
    if (attr->align > own)
        own = attr->align;
    mem->align = align > mem->ty->align ? align : mem->ty->align;
    mem->explicit_align = align == basety->decl_align ? own : align;
}

// The alignment of an ordinary member of `ty`. `packed` drops the implicit one;
// `#pragma pack(N)` caps every kind.
static int packed_member_align(const Type *ty, const Member *mem) {
    int align = !ty->is_packed && !mem->is_packed ? mem->align
                : mem->explicit_align             ? mem->explicit_align
                                                  : 1;
    return ty->pack_align && ty->pack_align < align ? ty->pack_align : align;
}

// The alignment bit-field `mem` of `ty` asks for. `#pragma pack(N)` caps it, and
// overrides `packed` when both apply, as in clang and gcc.
static int bitfield_align(const Type *ty, const Member *mem) {
    bool packed = (ty->is_packed || mem->is_packed) && mem->bit_width;
    int  cap    = mem->bit_width ? ty->pack_align : 0;
    int  align  = packed && !cap ? 1 : mem->ty->align;
    if (align < mem->explicit_align)
        align = mem->explicit_align;
    return cap && cap < align ? cap : align;
}

// Places a bit-field at the next free bit. One that would cross a boundary of
// its type starts a new unit, unless `#pragma pack` applies.
static void place_bitfield(Type *ty, Member *mem, int *bits) {
    int unit  = mem->ty->size * 8;
    int align = bitfield_align(ty, mem) * 8;
    int cap   = ty->pack_align;
    if ((ty->is_packed || mem->is_packed) && !mem->explicit_align)
        align = 1;
    if (!cap && *bits % align + mem->bit_width > unit)
        *bits = align_to(*bits, align);
    else if (mem->explicit_align && (!cap || mem->explicit_align <= cap))
        *bits = align_to(*bits, mem->explicit_align * 8);

    mem->is_tight = ty->is_packed || mem->is_packed || cap ||
                    mem->ty->align < mem->ty->size ||
                    *bits % unit + mem->bit_width > unit; // by its aligned(N)
    if (mem->is_tight)
        unit = 8;
    mem->offset     = align_down(*bits, unit) / 8;
    mem->bit_offset = *bits % unit;
    *bits          += mem->bit_width;
}

// Gathers the custom attributes written on one member: the declspec's (shared
// by every declarator of the declaration, so cloned), the declarator's and a
// trailing bit-field suffix's. They then belong to the member, not its type.
static void collect_member_attrs(VirtualMachine *vm, Member *mem, VarAttr *attr,
                                 CustomAttrUse *suffix, Type *owner,
                                 bool is_anonymous) {
    ignore_linkage(vm, mem->ty, attr, mem->name ? mem->name : mem->tok,
                   "a member");
    append_custom_attr_list(&mem->custom_attrs,
                            clone_custom_attr_list(vm, attr->custom_attrs));
    if (!is_anonymous && type_attrs(mem->ty)->custom_attrs) {
        append_custom_attr_list(
            &mem->custom_attrs,
            clone_custom_attr_list(vm, type_attrs(mem->ty)->custom_attrs));
        mem->ty               = copy_type(vm, mem->ty);
        type_attrs_mut(vm, mem->ty)->custom_attrs = NULL;
    }
    append_custom_attr_list(&mem->custom_attrs, suffix);
    queue_member_attrs(vm, mem, owner);
}

static void check_member_type(VirtualMachine *vm, Token *name, Token *tok,
                              Type *ty) {
    // `T a[]` is a flexible array member.
    const char *problem =
        ty->kind == TY_FUNC   ? "declared as a function"
        : ty->kind == TY_VOID ? "declared void"
        : ty->kind == TY_VLA  ? "must have a constant length"
        : ty->kind != TY_ARRAY && type_is_incomplete(ty)
            ? "has incomplete type"
            : NULL;
    if (!problem)
        return;
    if (!name) // an unnamed bit-field
        error_tok(vm, tok, "field %s", problem);
    error_tok(vm, name, "field '%.*s' %s", name->len, name->loc, problem);
}

Token *skip_group(Token *tok) {
    int depth = 0;
    for (; tok->kind != TK_EOF; tok = tok->next) {
        if (equal(tok, "(") || equal(tok, "[") || equal(tok, "{"))
            depth++;
        else if ((equal(tok, ")") || equal(tok, "]") || equal(tok, "}")) &&
                 --depth == 0)
            return tok->next;
    }
    return tok;
}

// The token after the attribute at tok; tok when there is none.
Token *skip_attribute(Token *tok) {
    if (equal(tok, "[") && equal(tok->next, "["))
        return skip_group(tok);
    if ((equal(tok, "__attribute__") || equal(tok, "__attribute")) &&
        equal(tok->next, "("))
        return skip_group(tok->next);
    return tok;
}

// Whether tok, before a declared name, says nothing of its type.
static bool is_no_type(Token *tok) {
    static const char *const words[] = {
        "const",  "volatile",   "restrict", "_Atomic",   "static",
        "extern", "inline",     "__inline", "__inline__", "register",
        "struct", "union",      "enum",     "_Noreturn", "constexpr",
        "auto",   "__const",    "__volatile__", "__extension__"};
    for (size_t i = 0; i < sizeof(words) / sizeof(*words); i++)
        if (equal(tok, words[i]))
            return true;
    return false;
}

// The "(" of `operator+(`, an operator written as a function's name. `int
// operator[3];` and `int operator = (1);` declare a member.
Token *cc_operator_params(Token *tok) {
    if (*tok->loc != 'o')
        return NULL;
    Token *t = tok->next;
    if (!equal(tok, "operator") || t->kind != TK_PUNCT || equal(t, "(") ||
        equal(t, "=") || equal(t, ",") || equal(t, ":") || equal(t, ";") ||
        equal(t, ")"))
        return NULL;
    t = equal(t, "<=") && equal(t->next, ">") && !t->next->has_space
            ? t->next->next
        : equal(t, "[") ? (equal(t->next, "]") ? t->next->next : t)
                        : t->next;
    return equal(t, "(") ? t : NULL;
}

// Whether tok starts `type name(...);` or `type name(...) { ... }`, which no
// member does; `T (x);` declares a member x.
static bool is_struct_function(Token *tok, StructFn *fn) {
    Token *prev  = NULL;
    bool   typed = false;
    *fn          = (StructFn){.start = tok};
    for (Token *t = tok; t->kind != TK_EOF;) {
        Token *past = skip_attribute(t);
        if (past != t) {
            typed |= prev && !is_no_type(prev);
            t    = past;
            prev = NULL;
            continue;
        }
        Token *op = cc_operator_params(t);
        if (op && (typed || (prev && !is_no_type(prev)))) {
            typed = true;
            prev  = t;
            t     = op;
        }
        if (equal(t, ";") || equal(t, "{") || equal(t, "}") || equal(t, "=") ||
            equal(t, ",") || equal(t, "[") || equal(t, ":"))
            return false;
        if (!equal(t, "(")) {
            typed |= prev && !is_no_type(prev);
            prev = t;
            t    = t->next;
            continue;
        }
        if (!prev || (!op && (equal(t->next, "*") || equal(t->next, "^"))))
            return false;
        Token *after = skip_group(t);
        if (prev->kind != TK_IDENT) { // typeof(...), _BitInt(...)
            typed |= !equal(prev, "_Alignas") && !equal(prev, "alignas");
            prev = NULL;
            t    = after;
            continue;
        }
        for (Token *t = after; (after = skip_attribute(t)) != t;)
            t = after;
        if (!typed || (!equal(after, ";") && !equal(after, "{")))
            return false;
        fn->name   = prev;
        fn->params = t;
        fn->body   = after;
        fn->end  = equal(after, "{") ? skip_group(after) : after->next;
        return true;
    }
    return false;
}

// Marks the files with functions in a struct body, which the host compiler
// cannot read. Before the parse, which asks of each type it meets whether the
// host sees its header.
void mark_struct_function_files(VirtualMachine *vm, Token *tok) {
    if (vm->compiler.comptime.in_macro_mode || !cc_struct_functions_handler(vm))
        return;
    for (; tok->kind != TK_EOF; tok = tok->next) {
        if (!equal(tok, "struct") && !equal(tok, "union"))
            continue;
        Token *t = tok->next;
        for (Token *past; (past = skip_attribute(t)) != t;)
            t = past;
        if (t->kind == TK_IDENT)
            t = t->next;
        if (!equal(t, "{"))
            continue;
        StructFn fn;
        bool     found = false;
        for (t = t->next; !found && t->kind != TK_EOF && !equal(t, "}");) {
            found = is_struct_function(t, &fn);
            while (!found && t->kind != TK_EOF && !equal(t, ";") &&
                   !equal(t, "}"))
                t = equal(t, "{") || equal(t, "(") || equal(t, "[")
                        ? skip_group(t)
                        : t->next;
            if (equal(t, ";"))
                t = t->next;
        }
        if (found)
            cc_mark_cccc_only_file(vm, cc_token_used_in(fn.name)->name);
    }
}

// The next function declared or defined from tok on, at file scope.
static bool next_function(Token **tok, StructFn *fn) {
    while ((*tok)->kind != TK_EOF) {
        if (is_struct_function(*tok, fn)) {
            *tok = fn->end;
            return true;
        }
        bool more = true;
        while (more && (*tok)->kind != TK_EOF) {
            more = !equal(*tok, ";") && !equal(*tok, "{");
            *tok = equal(*tok, "{") || equal(*tok, "(") || equal(*tok, "[")
                       ? skip_group(*tok)
                       : (*tok)->next;
        }
    }
    return false;
}

// Records what the handler wrote by name token, so that a mark it copied to a
// declaration and a definition runs once (see run_fn_custom_attrs).
void note_struct_functions(VirtualMachine *vm, PendingStruct *p) {
    HashMap  bodies = {};
    HashMap *decls  = &vm->compiler.struct_fn_decls;
    for (int i = 1; i >= 0; i--) {
        StructFn fn;
        for (Token *t = p->out[i]; t && next_function(&t, &fn);) {
            StructFnDecl *d =
                arena_alloc(&vm->compiler.parser_arena, sizeof(*d));
            char *name = arena_strndup(vm, fn.name->loc, fn.name->len);
            *d = (StructFnDecl){.owner = p->owner, .is_body = i == 1};
            if (i)
                hashmap_put(&bodies, name, d);
            else
                d->has_body = hashmap_get(&bodies, name) != NULL;
            hashmap_put_int(decls, (long long)(intptr_t)fn.name, d);
        }
    }
    hashmap_deinit(&bodies);
}

static void queue_struct_function(VirtualMachine *vm, Type *owner,
                                  StructFn fn) {
    // The comptime copy of a struct shares only its layout.
    if (vm->compiler.comptime.in_macro_mode || vm->compiler.in_type_lookahead)
        return;
    if (type_agg(owner)->block_scope)
        error_tok(vm, fn.name,
                  "a %s inside a function cannot have functions in its body",
                  owner->kind == TY_UNION ? "union" : "struct");
    PendingStruct **link = &vm->compiler.pending_structs;
    while (*link && (*link)->owner != owner)
        link = &(*link)->next;
    PendingStruct *p = *link;
    if (!p) {
        p  = arena_alloc(&vm->compiler.parser_arena, sizeof(*p));
        *p = (PendingStruct){.owner = owner};
        p->fns_end = &p->fns;
        *link      = p;
    }
    StructFn *copy = arena_alloc(&vm->compiler.parser_arena, sizeof(*copy));
    *copy          = fn;
    *p->fns_end    = copy;
    p->fns_end     = &copy->next;
}

// struct-members = (declspec declarator (","  declarator)* ";")*
static void struct_members(VirtualMachine *vm, Token **rest, Token *tok,
                           Type *ty) {
    Member  head = {};
    Member *cur  = &head;
    int     idx  = 0;
    StaticAssertRecord **asserts = &type_agg_mut(vm, ty)->member_asserts;
    int saved_defer              = vm->compiler.defer_attr_args;
    int saved_type_name          = vm->compiler.in_type_name;
    vm->compiler.defer_attr_args = 1;
    vm->compiler.in_type_name    = 0;
    bool takes_functions         = cc_struct_functions_handler(vm) != NULL;

    while (!equal(tok, "}")) {
        StructFn fn;
        if (!vm->compiler.comptime.in_macro_mode &&
            is_struct_function(tok, &fn) && fn.params != fn.name->next &&
            (!takes_functions || !cc_operators_included(vm)))
            error_tok(vm, fn.name,
                      "an operator in a struct or union needs "
                      "#include <cccc/%s.h>",
                      takes_functions ? "operators" : "methods");
        if (takes_functions && is_struct_function(tok, &fn)) {
            queue_struct_function(vm, ty, fn);
            tok = fn.end;
            continue;
        }
        // a `#pragma pack` between two members of one struct changes
        // GCC's per-member alignment mid-declaration, a form this
        // implementation doesn't support -- reject it explicitly rather than
        // silently applying the struct's opening pack value to every member
        // (or vice versa), which would just be a narrower reincarnation of
        // the original "accepted, not honoured" bug.
        if (tok_state(tok)->pack_align != ty->pack_align)
            error_tok(vm, tok,
                      "#pragma pack changed inside a struct/union body is "
                      "not supported -- move it outside the declaration");
        if (equal(tok, "_Static_assert") || equal(tok, "static_assert")) {
            StaticAssertRecord *rec = arena_alloc(&vm->compiler.parser_arena,
                                                  sizeof(StaticAssertRecord));
            *rec     = (StaticAssertRecord){.tok = tok};
            tok      = static_assert_decl(vm, tok, &rec->cond, &rec->msg,
                                          &rec->msg_len);
            *asserts = rec;
            asserts  = &rec->next;
            continue;
        }

        Token  *start  = tok;
        VarAttr attr   = {.in_member_list = true};
        Type   *basety = declspec(vm, &tok, tok, &attr);
        bool first = true;

        if (attr.defines_tag && !(attr.anon_aggregate && equal(tok, ";")))
            resolve_member_attr_args(vm, type_agg(basety)->members);

        // Anonymous struct member
        Token *anon_tok = tok;
        if ((basety->kind == TY_STRUCT || basety->kind == TY_UNION) &&
            consume(vm, &tok, tok, ";")) {
            bool ms_member =
                vm->compiler.ms_extensions && attr.ms_member_spec;
            if (ms_member && basety->size < 0)
                error_tok(vm, anon_tok, "field has incomplete type");
            if (!attr.anon_aggregate && !ms_member) {
                warn_tok(vm, anon_tok, CCCC_WARN_EMPTY_DECLARATION,
                         "declaration does not declare anything");
                continue;
            }
            if (vm->compiler.c_std < CCCC_STD_C11)
                warn_tok(vm, anon_tok, CCCC_WARN_PEDANTIC,
                         "anonymous structs/unions are a C11 extension");
            Member *mem =
                arena_alloc(&vm->compiler.parser_arena, sizeof(Member));
            memset(mem, 0, sizeof(Member));
            mem->ty  = basety;
            mem->idx = idx++;
            mem->tok = anon_tok;
            collect_member_attrs(vm, mem, &attr, NULL, ty, true);
            set_member_align(vm, mem, anon_tok, basety, &attr, 0);
            mem->is_packed = PACKS_LIKE_CLANG && attr.is_packed;
            cur = cur->next = mem;
            continue;
        }

        if (equal(tok, ";") && tok != start)
            warn_tok(vm, start, CCCC_WARN_EMPTY_DECLARATION,
                     "declaration does not declare anything");

        // Regular struct members
        while (!consume(vm, &tok, tok, ";")) {
            if (!first)
                tok = skip(vm, tok, ",");
            first = false;

            Member *mem =
                arena_alloc(&vm->compiler.parser_arena, sizeof(Member));
            memset(mem, 0, sizeof(Member));
            DeclName dn;
            mem->ty   = declarator(vm, &tok, tok, basety, &dn);
            mem->name = dn.tok;
            mem->idx  = idx++;
            if (!mem->name && !equal(tok, ":"))
                error_tok(vm, tok, "expected member name");
            check_member_type(vm, mem->name, tok, mem->ty);
            CustomAttrUse *mem_extra_attrs = NULL;

            mem->is_packed = attr.is_packed || dn.is_packed ||
                             (PACKS_LIKE_CLANG && mem->ty->kind == TY_PTR &&
                              mem->ty->is_packed);
            set_member_align(vm, mem, mem->name ? mem->name : tok, basety,
                             &attr, dn.align);

            if (consume(vm, &tok, tok, ":")) {
                mem->is_bitfield = true;
                vm->compiler.in_bitfield_width = true;
                mem->bit_width                 = const_int_expr(vm, &tok, tok);
                vm->compiler.in_bitfield_width = false;
                if (mem->bit_width < 0)
                    error_tok(vm, tok, "negative bit-field width");
                if (mem->bit_width >
                    (is_bool_valued(mem->ty) ? 1 : mem->ty->size * CHAR_BIT))
                    error_tok(vm, tok, "bit-field width exceeds its type");

                // Attributes after the width, in either spelling and any
                // order (`int b : 5 __attribute__((aligned(16)));` -- gcc
                // honors aligned(N) on a bit-field). `[[...]]` here is a cccc
                // extension (gcc rejects it); it is what `[[cccc::name]]`
                // rewrites to.
                Token  *bf_tok  = tok;
                VarAttr bf_attr = {};
                for (Token *prev = NULL; prev != tok;) {
                    prev = tok;
                    tok  = attribute_list(vm, tok, NULL, &bf_attr);
                    tok  = c23_attribute_list(vm, tok, NULL, &bf_attr);
                }
                mem_extra_attrs = bf_attr.custom_attrs;

                // _Alignas/alignas on a bit-field is rejected outright by
                // gcc ("alignment specified for bit-field") -- cccc must
                // reject it too, whether it came from the declspec (before
                // the ':') or, in principle, from this suffix position.
                if (attr.align || bf_attr.align) {
                    if (mem->name)
                        error_tok(vm, mem->name,
                                  "alignment specified for bit-field '%.*s'",
                                  mem->name->len, mem->name->loc);
                    else
                        error_tok(vm, bf_tok,
                                  "alignment specified for bit-field");
                }

                if (bf_attr.gnu_align) {
                    // Same reason as declarator()'s suffix-attribute
                    // handling above: copy_type() stops the alignment
                    // leaking onto a sibling bit-field sharing this
                    // declarator's basety (`int b : 5
                    // __attribute__((aligned(16))), d : 3;`).
                    mem->ty = copy_type(vm, mem->ty);
                    if (bf_attr.gnu_align > mem->ty->decl_align)
                        mem->ty->decl_align = bf_attr.gnu_align;
                    set_member_align(vm, mem, mem->name ? mem->name : bf_tok,
                                     basety, &attr, bf_attr.gnu_align);
                }
                mem->is_packed |= bf_attr.is_packed;

                mem->ty = apply_var_attrs_to_type(vm, mem->ty, &bf_attr);
            }
            collect_member_attrs(vm, mem, &attr, mem_extra_attrs, ty, false);
            if (equal(tok, "="))
                tok = cc_member_default(vm, tok, mem);
            drop_cleanup_attr(vm, mem->ty, &attr, mem->name);

            cur = cur->next = mem;
        }
    }

    for (Member *m = head.next; ty->kind == TY_STRUCT && m && m->next;
         m         = m->next)
        if (m->ty->kind == TY_ARRAY && m->ty->array_len < 0)
            error_tok(vm, m->name, "flexible array member not at end of struct");

    // If the last element is an array of incomplete type, it's
    // called a "flexible array member". It should behave as if
    // if were a zero-sized array.
    if (cur != &head && cur->ty->kind == TY_ARRAY && cur->ty->array_len < 0) {
        if (vm->compiler.c_std < CCCC_STD_C99)
            error_tok(vm, cur->name ? cur->name : *rest,
                      "flexible array members are not available before C99");
        Type *declared = cur->ty;
        cur->ty        = array_of(vm, declared->base, 0);
        ty->is_flexible = true;
    }

    vm->compiler.defer_attr_args = saved_defer;
    vm->compiler.in_type_name    = saved_type_name;

    *rest       = tok->next;
    type_agg_mut(vm, ty)->members = head.next;
    cc_check_member_defaults(vm, head.next);
}

static void apply_semantic_attr(VirtualMachine *vm, Type *ty, VarAttr *attr,
                                Token *tok, bool unused, bool deprecated,
                                bool nodiscard, char *message) {
    if (ty) {
        ty->is_maybe_unused |= unused;
        ty->is_deprecated   |= deprecated;
        ty->is_nodiscard    |= nodiscard;
        if (message) {
            if (deprecated)
                type_attrs_mut(vm, ty)->deprecated_msg = message;
            if (nodiscard)
                type_attrs_mut(vm, ty)->nodiscard_msg = message;
        }
    }
    if (attr) {
        attr->is_maybe_unused |= unused;
        attr->is_deprecated   |= deprecated;
        attr->is_nodiscard    |= nodiscard;
        if (message) {
            if (deprecated)
                attr->deprecated_msg = message;
            if (nodiscard)
                attr->nodiscard_msg = message;
        }
        if (unused || deprecated || nodiscard)
            attr->attribute_tok = tok;
    }
}

Type *apply_var_attrs_to_type(VirtualMachine *vm, Type *ty, VarAttr *attr) {
    if (!attr ||
        (!attr->is_maybe_unused && !attr->is_deprecated && !attr->is_noreturn &&
         !attr->is_nodiscard && !attr->is_pure && !attr->is_func_const &&
         !attr->is_gnu_inline && !attr->format_style && !attr->cleanup_fn &&
         !attr->attr_error_msg && !attr->attr_warning_msg &&
         !attr->nonnull_all && !attr->nonnull_mask && !attr->returns_nonnull &&
         !attr->is_constructor && !attr->is_destructor && !attr->is_sentinel &&
         !attr->alloc_size_idx && !attr->is_malloc && !attr->deallocs &&
         !attr->opaque &&
         !attr->is_weak && !attr->alias_target && !attr->mode &&
         !attr->vector_tok && !attr->may_alias && !attr->transparent_union))
        return ty;
    if (attr->mode)
        ty = mode_type(vm, ty, attr->mode);
    if (attr->vector_tok) {
        ty = vector_type(vm, ty, attr->vector_bytes, attr->vector_tok);
        attr->vector_tok = NULL;
    }
    ty = apply_type_flags(vm, ty, attr);

    ty = copy_type(vm, ty);
    if (attr->opaque)
        type_attrs_mut(vm, ty)->opaque =
            cc_opaque_merge(vm, type_attrs(ty)->opaque, attr->opaque);
    if (attr->is_weak)
        type_attrs_mut(vm, ty)->weak = true;
    if (attr->alias_target)
        type_attrs_mut(vm, ty)->alias_target = attr->alias_target;
    apply_semantic_attr(
        vm, ty, NULL, attr->attribute_tok, attr->is_maybe_unused,
        attr->is_deprecated, attr->is_nodiscard,
        attr->deprecated_msg ? attr->deprecated_msg : attr->nodiscard_msg);
    if (attr->is_noreturn && ty->kind == TY_FUNC)
        ty->is_noreturn = true;
    if ((attr->is_pure || attr->is_func_const) && ty->kind == TY_FUNC) {
        // As in gcc and clang: with no result, there is nothing to be pure.
        if (ty->return_ty->kind != TY_VOID) {
            ty->is_pure       |= attr->is_pure;
            ty->is_func_const |= attr->is_func_const;
        } else if (!vm->compiler.in_type_lookahead) {
            warn_tok(vm, attr->pure_tok, CCCC_WARN_ATTRIBUTES,
                     "'%s' attribute on a function returning 'void' ignored",
                     attr->is_func_const ? "const" : "pure");
        }
    }
    if (attr->is_gnu_inline && ty->kind == TY_FUNC)
        ty->is_gnu_inline = true;
    if (attr->format_style && ty->kind == TY_FUNC) {
        type_attrs_mut(vm, ty)->format_style        = attr->format_style;
        type_attrs_mut(vm, ty)->format_string_index = attr->format_string_index;
        type_attrs_mut(vm, ty)->format_fmt_first_arg =
            attr->format_fmt_first_arg;
    }
    // Transport cleanup_fn through the type so new_var() can pick it up.
    // (cleanup is a variable attribute, not a real type attribute.)
    if (attr->cleanup_fn)
        type_attrs_mut(vm, ty)->cleanup_fn = attr->cleanup_fn;
    if (attr->attr_error_msg && ty->kind == TY_FUNC)
        type_attrs_mut(vm, ty)->attr_error_msg = attr->attr_error_msg;
    if (attr->attr_warning_msg && ty->kind == TY_FUNC)
        type_attrs_mut(vm, ty)->attr_warning_msg = attr->attr_warning_msg;
    if (ty->kind == TY_FUNC) {
        if (attr->nonnull_all)
            ty->nonnull_all = true;
        type_attrs_mut(vm, ty)->nonnull_mask |= attr->nonnull_mask;
        if (attr->returns_nonnull)
            ty->returns_nonnull = true;
        if (attr->is_sentinel) {
            ty->is_sentinel  = true;
            type_attrs_mut(vm, ty)->sentinel_pos = attr->sentinel_pos;
        }
        if (attr->alloc_size_idx) {
            type_attrs_mut(vm, ty)->alloc_size_idx  = attr->alloc_size_idx;
            type_attrs_mut(vm, ty)->alloc_size_idx2 = attr->alloc_size_idx2;
        }
        if (attr->is_malloc)
            ty->is_malloc = true;
        if (attr->deallocs)
            type_attrs_mut(vm, ty)->deallocs =
                merge_deallocs(vm, type_attrs(ty)->deallocs, attr->deallocs);
        if (attr->is_constructor) {
            ty->is_constructor = true;
            type_attrs_mut(vm, ty)->init_priority = attr->init_priority;
        }
        if (attr->is_destructor) {
            ty->is_destructor = true;
            type_attrs_mut(vm, ty)->init_priority = attr->init_priority;
        }
    }
    return ty;
}

static void inherit_semantic_attrs(VirtualMachine *vm, Type *dst, Type *src) {
    if (!dst || !src)
        return;
    dst->is_maybe_unused |= src->is_maybe_unused;
    dst->is_deprecated   |= src->is_deprecated;
    dst->is_nodiscard    |= src->is_nodiscard;
    dst->is_noreturn     |= src->is_noreturn;
    dst->is_pure         |= src->is_pure;
    dst->is_func_const   |= src->is_func_const;
    dst->is_gnu_inline   |= src->is_gnu_inline;
    // Writes allocate dst's attrs group, so only write what src actually sets:
    // dst may be a shared singleton such as ty_int.
    const TypeAttrs *sa = type_attrs(src);
    if (sa->deprecated_msg && !type_attrs(dst)->deprecated_msg)
        type_attrs_mut(vm, dst)->deprecated_msg = sa->deprecated_msg;
    if (sa->nodiscard_msg && !type_attrs(dst)->nodiscard_msg)
        type_attrs_mut(vm, dst)->nodiscard_msg = sa->nodiscard_msg;
    if (sa->attr_error_msg && !type_attrs(dst)->attr_error_msg)
        type_attrs_mut(vm, dst)->attr_error_msg = sa->attr_error_msg;
    if (sa->attr_warning_msg && !type_attrs(dst)->attr_warning_msg)
        type_attrs_mut(vm, dst)->attr_warning_msg = sa->attr_warning_msg;
    if (sa->format_style) {
        TypeAttrs *da            = type_attrs_mut(vm, dst);
        da->format_style         = sa->format_style;
        da->format_string_index  = sa->format_string_index;
        da->format_fmt_first_arg = sa->format_fmt_first_arg;
    }
    dst->nonnull_all |= src->nonnull_all;
    if (sa->nonnull_mask)
        type_attrs_mut(vm, dst)->nonnull_mask |= sa->nonnull_mask;
    dst->returns_nonnull |= src->returns_nonnull;
    if (src->is_sentinel) {
        dst->is_sentinel = true;
        if (sa->sentinel_pos)
            type_attrs_mut(vm, dst)->sentinel_pos = sa->sentinel_pos;
    }
    if (sa->alloc_size_idx) {
        TypeAttrs *da       = type_attrs_mut(vm, dst);
        da->alloc_size_idx  = sa->alloc_size_idx;
        da->alloc_size_idx2 = sa->alloc_size_idx2;
    }
    dst->is_malloc |= src->is_malloc;
    if (sa->deallocs)
        type_attrs_mut(vm, dst)->deallocs =
            merge_deallocs(vm, type_attrs(dst)->deallocs, sa->deallocs);
    if (src->is_constructor) {
        dst->is_constructor                    = true;
        type_attrs_mut(vm, dst)->init_priority = sa->init_priority;
    }
    if (src->is_destructor) {
        dst->is_destructor                     = true;
        type_attrs_mut(vm, dst)->init_priority = sa->init_priority;
    }
}

// Parse and discard an optimize attribute argument: (N) where N is an integer
// 0-4, or ("ON") where the string is "O0".."O4" or "-O0".."-O4" (GCC form).
// The VM has no optimiser, so the attribute has no effect -- it is still
// syntax-checked (a malformed argument is an error) and then ignored, for
// compatibility with GCC/Clang sources that carry it. Returns the token after
// the closing ')'.
static Token *parse_optimize_attr(VirtualMachine *vm, Token *tok, Type *ty,
                                  VarAttr *attr) {
    (void)ty;
    (void)attr;
    Token *attr_tok = tok;
    tok             = skip(vm, tok, "(");

    if (tok->kind == TK_NUM || tok->kind == TK_PP_NUM) {
        long long val;
        if (tok->kind == TK_NUM) {
            val = tok_lit(tok)->val;
        } else {
            char *ep = NULL;
            val      = strtoll(tok->loc, &ep, 10);
            if (ep == tok->loc)
                error_tok(vm, tok,
                          "optimize level must be an integer 0-4 (got '%.*s')",
                          tok->len, tok->loc);
        }
        if (val < 0 || val > 4)
            error_tok(vm, tok,
                      "optimize level must be an integer 0-4 (got %lld)", val);
        tok = tok->next;
    } else if (tok->kind == TK_STR) {
        const char *s = tok_lit(tok)->str;
        if (*s == '-')
            s++;
        if (*s != 'O' && *s != 'o')
            error_tok(
                vm, tok,
                "optimize string must be 'O0'–'O4' or '-O0'–'-O4' (got '%s')",
                tok_lit(tok)->str);
        s++;
        if (*s < '0' || *s > '4' || *(s + 1) != '\0')
            error_tok(
                vm, tok,
                "optimize string must be 'O0'–'O4' or '-O0'–'-O4' (got '%s')",
                tok_lit(tok)->str);
        tok = tok->next;
    } else {
        error_tok(vm, tok,
                  "optimize attribute expects an integer 0-4 or a string "
                  "like \"O2\" or \"-O2\"");
    }

    if (!vm->compiler.in_type_lookahead)
        warn_tok(vm, attr_tok, CCCC_WARN_IGNORED_FEATURES,
                 "'optimize' attribute ignored: the VM has no optimiser (use "
                 "a native build for host -O)");

    tok = skip(vm, tok, ")");
    return tok;
}

bool is_attr_name(Token *tok, char *name) {
    if (equal(tok, name))
        return true;
    int len = strlen(name);
    return tok->len == len + 4 && !memcmp(tok->loc, "__", 2) &&
           !memcmp(tok->loc + 2, name, len) &&
           !memcmp(tok->loc + 2 + len, "__", 2);
}

static bool site_is_cccc(const AttrSite *site) {
    return site->ns && equal(site->ns, "cccc");
}

// Archetype of format(<archetype>, i, j), with or without __x__ decoration.
// Returns 1 (printf) or 2 (scanf), the only styles checked; 0 for a known
// archetype CCCC does not check; -1 if unrecognized.
static int format_archetype_style(Token *tok) {
    static char *const printf_names[]    = {"printf", "gnu_printf", "printf0"};
    static char *const scanf_names[]     = {"scanf", "gnu_scanf"};
    static char *const unchecked_names[] = {
        "strftime",    "gnu_strftime",    "strfmon",  "ms_printf", "ms_scanf",
        "ms_strftime", "os_log",          "os_trace", "NSString",  "CFString",
        "kprintf",     "freebsd_kprintf", "syslog",   "zcmn_err"};
    for (size_t i = 0; i < sizeof printf_names / sizeof *printf_names; i++)
        if (is_attr_name(tok, printf_names[i]))
            return 1;
    for (size_t i = 0; i < sizeof scanf_names / sizeof *scanf_names; i++)
        if (is_attr_name(tok, scanf_names[i]))
            return 2;
    for (size_t i = 0; i < sizeof unchecked_names / sizeof *unchecked_names;
         i++)
        if (is_attr_name(tok, unchecked_names[i]))
            return 0;
    return -1;
}

// `tok` is at "(": the string literal opening the arguments (NULL if none)
// goes to *first_string, and the token after the matching ")" is returned.
static Token *skip_attr_args(Token *tok, char **first_string) {
    int depth = 1;
    tok       = tok->next;
    if (first_string)
        *first_string = tok->kind == TK_STR ? tok_lit(tok)->str : NULL;
    while (depth > 0) {
        if (equal(tok, "("))
            depth++;
        else if (equal(tok, ")"))
            depth--;
        tok = tok->next;
    }
    return tok;
}

static CustomAttrUse *record_custom_attr(VirtualMachine *vm, Type *ty,
                                         VarAttr *attr, Token *ns,
                                         Token *name_tok, Node *args,
                                         int arg_count, Token *args_tok) {
    if (vm->compiler.in_type_lookahead)
        return NULL;
    CustomAttrUse **list = attr ? &attr->custom_attrs
                           : ty ? &type_attrs_mut(vm, ty)->custom_attrs
                                : NULL;
    if (!list)
        error_tok(vm, name_tok, "custom attribute '%.*s' is not valid here",
                  name_tok->len, name_tok->loc);
    CustomAttrUse *use =
        append_custom_attr(vm, list, ns, name_tok, args, arg_count);
    use->args_tok = args_tok;
    return use;
}

// A copy of the tokens between the "(" at `open` and its ")", or NULL when
// there are none.
static Token *copy_attr_tokens(VirtualMachine *vm, Token *open) {
    Token *last = open, *end = skip_attr_args(open, NULL);
    while (last->next != end)
        last = last->next;
    return cc_copy_tokens(vm, open->next, last);
}

static bool is_func_type(Type *ty) {
    return ty && ty->kind == TY_FUNC;
}

// An optional `( ... )` argument list the attribute ignores.
static Token *skip_optional_args(Token *tok) {
    return equal(tok, "(") ? skip_attr_args(tok, NULL) : tok;
}

void clear_linkage(VirtualMachine *vm, Type *ty) {
    const TypeAttrs *ta = type_attrs(ty);
    if (!ta->opaque && !ta->weak && !ta->alias_target)
        return;
    TypeAttrs *m    = type_attrs_mut(vm, ty);
    m->opaque       = NULL;
    m->weak         = false;
    m->alias_target = NULL;
}

void ignore_linkage(VirtualMachine *vm, Type *ty, const VarAttr *attr,
                    Token *tok, const char *where) {
    const TypeAttrs *ta = ty ? type_attrs(ty) : NULL;
    bool             on_type =
        ta && (ta->opaque || ta->weak || ta->alias_target);
    bool on_decl =
        attr && (attr->opaque || attr->is_weak || attr->alias_target);
    if (!on_type && !on_decl)
        return;
    if (!vm->compiler.in_type_lookahead)
        warn_tok(vm, tok, CCCC_WARN_ATTRIBUTES,
                 "symbol attribute ignored on %s", where);
    if (on_type)
        clear_linkage(vm, ty);
}

OpaqueAttr *cc_opaque_merge(VirtualMachine *vm, OpaqueAttr *a,
                            const OpaqueAttr *b) {
    OpaqueAttr *head = NULL, **tail = &head;
    const OpaqueAttr *lists[] = {a, b};
    for (int i = 0; i < 2; i++)
        for (const OpaqueAttr *o = lists[i]; o; o = o->next) {
            OpaqueAttr *have = head;
            while (have && strcmp(have->text, o->text))
                have = have->next;
            if (have)
                continue;
            *tail = arena_alloc(&vm->compiler.parser_arena, sizeof **tail);
            **tail = (OpaqueAttr){.text = o->text};
            tail   = &(*tail)->next;
        }
    return head;
}

// `prefix`, the tokens from `start` to `end`, then `suffix`.
static void add_opaque(VirtualMachine *vm, VarAttr *attr, const char *prefix,
                       Token *start, Token *end, const char *suffix) {
    char  *text = NULL;
    size_t len  = 0;
    FILE  *f    = open_memstream(&text, &len);
    fputs(prefix, f);
    cc_print_token_run(f, start, end);
    fputs(suffix, f);
    fclose(f);
    OpaqueAttr one = {.text = arena_strdup(vm, text)};
    free(text);
    attr->opaque = cc_opaque_merge(vm, attr->opaque, &one);
}

// An attribute with no effect in the VM that the host compiler acts on. On a
// struct or union rather than a declaration it is dropped.
Token *attr_opaque(VirtualMachine *vm, Token *tok, const AttrSite *site,
                   Type *ty, VarAttr *attr) {
    Token *end = skip_optional_args(tok);
    if (vm->compiler.in_type_lookahead)
        return end;
    if (attr)
        add_opaque(vm, attr, "__attribute__((", site->name_tok, end, "))");
    else if (ty)
        warn_tok(vm, site->attr_tok, CCCC_WARN_ATTRIBUTES,
                 "'%.*s' ignored on a type", site->name_tok->len,
                 site->name_tok->loc);
    return end;
}

Token *attr_weak(VirtualMachine *vm, Token *tok, const AttrSite *site,
                 Type *ty, VarAttr *attr) {
    if (attr && !vm->compiler.in_type_lookahead)
        attr->is_weak = true;
    // The host needs it too, for what it links itself.
    return attr_opaque(vm, tok, site, ty, attr);
}

Token *attr_alias(VirtualMachine *vm, Token *tok, const AttrSite *site,
                  Type *ty, VarAttr *attr) {
    if (!attr && ty && !vm->compiler.in_type_lookahead)
        warn_tok(vm, site->attr_tok, CCCC_WARN_ATTRIBUTES,
                 "'alias' ignored on a type");
    if (!equal(tok, "(") || tok->next->kind != TK_STR ||
        tok_lit(tok->next)->ty->base->kind != TY_CHAR ||
        !equal(tok->next->next, ")"))
        error_tok(vm, site->name_tok, "'alias' expects a string literal");
    if (attr && !vm->compiler.in_type_lookahead)
        attr->alias_target = arena_strdup(vm, tok_lit(tok->next)->str);
    return tok->next->next->next;
}

Token *attr_mode(VirtualMachine *vm, Token *tok, const AttrSite *site,
                 Type *ty, VarAttr *attr) {
    (void)ty;
    if (!equal(tok, "(") ||
        (tok->next->kind != TK_IDENT && tok->next->kind != TK_KEYWORD) ||
        !equal(tok->next->next, ")"))
        error_tok(vm, site->name_tok, "'mode' expects a machine mode name");
    if (attr && !vm->compiler.in_type_lookahead)
        attr->mode = tok->next;
    return tok->next->next->next;
}

Token *attr_vector_size(VirtualMachine *vm, Token *tok, const AttrSite *site,
                        Type *ty, VarAttr *attr) {
    (void)ty;
    tok      = skip(vm, tok, "(");
    int size = const_int_expr(vm, &tok, tok);
    tok      = skip(vm, tok, ")");
    if (attr && !vm->compiler.in_type_lookahead) {
        attr->vector_bytes = size;
        attr->vector_tok   = site->name_tok;
    } else if (!vm->compiler.in_type_lookahead) {
        error_tok(vm, site->name_tok,
                  "'vector_size' applies to a declaration's type");
    }
    return tok;
}

// An array of `bytes / sizeof(ty)` scalars, with a vector's size and alignment.
static Type *vector_type(VirtualMachine *vm, Type *ty, long long bytes,
                         Token *tok) {
    if ((!is_integer(ty) && !is_flonum(ty) && !is_float16(ty)) ||
        ty->kind == TY_BOOL || ty->kind == TY_ENUM ||
        (ty->kind == TY_BITINT && ty->bit_width != 128))
        error_tok(vm, tok,
                  "'vector_size' needs an integer or floating element, not "
                  "'_Bool', an enum or '_BitInt'");
    if (bytes <= 0 || bytes % ty->size)
        error_tok(vm, tok,
                  "'vector_size' must be a multiple of the element size");
    long long lanes = bytes / ty->size;
    if (lanes & (lanes - 1))
        error_tok(vm, tok,
                  "'vector_size' must give a power of two of elements, not %lld",
                  lanes);
    return vector_of(vm, ty, (int)lanes);
}

Type *vector_of(VirtualMachine *vm, Type *elem, int lanes) {
    Type *vec      = array_of(vm, elem, lanes);
    vec->is_vector = true;
#if defined(__aarch64__)
    vec->align = vec->size < 16 ? vec->size : 16;
#else
    vec->align = vec->size;
#endif
    return vec;
}

Token *attr_may_alias(VirtualMachine *vm, Token *tok, const AttrSite *site,
                      Type *ty, VarAttr *attr) {
    (void)vm;
    (void)site;
    if (attr)
        attr->may_alias = true;
    else if (ty && (ty->kind == TY_STRUCT || ty->kind == TY_UNION))
        ty->is_may_alias = true;
    return tok;
}

Token *attr_transparent_union(VirtualMachine *vm, Token *tok,
                              const AttrSite *site, Type *ty, VarAttr *attr) {
    if (attr)
        attr->transparent_union = site->attr_tok;
    else if (ty && ty->kind == TY_UNION)
        ty->is_transparent_union = true;
    else if (!vm->compiler.in_type_lookahead)
        warn_tok(vm, site->attr_tok, CCCC_WARN_ATTRIBUTES,
                 "'transparent_union' ignored: it applies to a union");
    return tok;
}

// The type `mode(m)` makes of `ty`, which only gives it a class and a sign.
static Type *mode_type(VirtualMachine *vm, Type *ty, Token *mode) {
    const char *s   = mode->loc;
    int         len = mode->len;
    if (len > 4 && !strncmp(s, "__", 2) && !strncmp(s + len - 2, "__", 2)) {
        s   += 2;
        len -= 4;
    }
#define IS_MODE(m) (len == (int)strlen(m) && !strncmp(s, m, len))
    bool  is_int = is_integer(ty), is_float = is_flonum(ty) && !is_complex(ty);
    bool  u      = ty->is_unsigned;
    Type *base   = NULL;
    if (IS_MODE("QI") || IS_MODE("byte"))
        base = !is_int ? NULL : u ? ty_uchar : ty_schar;
    else if (IS_MODE("HI"))
        base = !is_int ? NULL : u ? ty_ushort : ty_short;
    else if (IS_MODE("SI"))
        base = !is_int ? NULL : u ? ty_uint : ty_int;
    else if (IS_MODE("DI") || IS_MODE("word") || IS_MODE("pointer"))
        base = !is_int ? NULL : u ? ty_ulong : ty_long;
    else if (IS_MODE("TI"))
        base = !is_int ? NULL : bitint_type(vm, mode, 128, u);
    else if (IS_MODE("HF"))
        base = is_float ? ty_float16 : NULL;
    else if (IS_MODE("SF"))
        base = is_float ? ty_float : NULL;
    else if (IS_MODE("DF"))
        base = is_float ? ty_double : NULL;
    else if (IS_MODE("SC"))
        base = is_complex(ty) ? ty_fcomplex : NULL;
    else if (IS_MODE("DC"))
        base = is_complex(ty) ? ty_dcomplex : NULL;
    // TFmode is IEEE binary128 and XFmode the x87 format; `long double` is
    // at most one of them, whatever its size.
#if LDBL_MANT_DIG == 113
    else if (IS_MODE("TF"))
        base = is_float ? ty_ldouble : NULL;
    else if (IS_MODE("TC"))
        base = is_complex(ty) ? ty_ldcomplex : NULL;
#elif LDBL_MANT_DIG == 64
    else if (IS_MODE("XF"))
        base = is_float ? ty_ldouble : NULL;
    else if (IS_MODE("XC"))
        base = is_complex(ty) ? ty_ldcomplex : NULL;
#endif
    // glibc declares __cfloat16 with it. There is no complex _Float16, so
    // give the layout without the arithmetic.
    else if (IS_MODE("HC"))
        base = is_complex(ty) ? array_of(vm, ty_float16, 2) : NULL;
    else
        error_tok(vm, mode, "mode '%.*s' is not supported", mode->len,
                  mode->loc);
#undef IS_MODE
    if (!base)
        error_tok(vm, mode, "mode '%.*s' does not apply to this type",
                  mode->len, mode->loc);
    Type *result        = copy_type(vm, base);
    result->is_const    = ty->is_const;
    result->is_volatile = ty->is_volatile;
    if (ty->is_atomic)
        set_atomic(result);
    return result;
}

// gcc and clang ignore the attribute on a union that cannot be passed as its
// first member.
void make_transparent_union(VirtualMachine *vm, Type *ty, Token *tok) {
    Member *first = ty->kind == TY_UNION ? type_agg(ty)->members : NULL;
    bool    ok    = first != NULL;
    for (Member *m = first; m; m = m->next)
        ok &= m->ty->size <= first->ty->size;
    ty->is_transparent_union = ok;
    if (!ok && !vm->compiler.in_type_lookahead)
        warn_tok(vm, tok, CCCC_WARN_ATTRIBUTES,
                 "'transparent_union' ignored: it needs a union whose first "
                 "member is the largest");
}

// `may_alias` and `transparent_union` as written on a declaration of `ty`.
Type *apply_type_flags(VirtualMachine *vm, Type *ty, VarAttr *attr) {
    if (!attr->may_alias && !attr->transparent_union)
        return ty;
    ty                = copy_type(vm, ty);
    ty->is_may_alias |= attr->may_alias;
    if (attr->transparent_union)
        make_transparent_union(vm, ty, attr->transparent_union);
    return ty;
}

// `[[gnu::assume(e)]];` is an optimizer hint.
Token *attr_assume(VirtualMachine *vm, Token *tok, const AttrSite *site,
                   Type *ty, VarAttr *attr) {
    (void)ty;
    if (!equal(tok, "(")) {
        if (!vm->compiler.in_type_lookahead)
            error_tok(vm, site->name_tok,
                      "'assume' requires an expression argument");
        return tok;
    }
    if (attr && attr->stmt_attrs)
        attr->assume_args = tok;
    else if (!vm->compiler.in_type_lookahead)
        warn_tok(vm, site->attr_tok, CCCC_WARN_UNKNOWN_ATTRIBUTES,
                 "'assume' attribute ignored: it applies to an empty "
                 "statement");
    return skip_optional_args(tok);
}

Token *attr_optimize(VirtualMachine *vm, Token *tok, const AttrSite *site,
                     Type *ty, VarAttr *attr) {
    if (!equal(tok, "("))
        error_tok(vm, site->attr_tok,
                  "optimize attribute requires a level argument, "
                  "e.g. [[cccc::optimize(2)]] or "
                  "[[cccc::optimize(\"O2\")]]");
    Token *end = parse_optimize_attr(vm, tok, ty, attr);
    if (attr && !vm->compiler.in_type_lookahead)
        add_opaque(vm, attr, "__CCCC_OPTIMIZE", tok, end, "");
    return end;
}

// Scope-exit callback.
Token *attr_cleanup(VirtualMachine *vm, Token *tok, const AttrSite *site,
                    Type *ty, VarAttr *attr) {
    (void)site;
    (void)ty;
    tok = skip(vm, tok, "(");
    if (tok->kind != TK_IDENT)
        error_tok(vm, tok, "expected function name in cleanup attribute");
    Token *fn_tok = tok;
    tok           = skip(vm, tok->next, ")");
    if (!vm->compiler.in_type_lookahead && !attr)
        cleanup_on_type(vm, fn_tok);
    if (!vm->compiler.in_type_lookahead && attr) {
        VarScope *sc = find_var(vm, fn_tok);
        if (!sc || !sc->var || !sc->var->is_function)
            error_tok(vm, fn_tok, "cleanup argument '%.*s' is not a function",
                      fn_tok->len, fn_tok->loc);
        attr->cleanup_fn  = sc->var;
        attr->cleanup_tok = fn_tok;
    }
    return tok;
}

static void warn_ignored_after_brace(VirtualMachine *vm, const AttrSite *site,
                                     Type *ty) {
    if (ty && site->c23 && !site->allow_ty_align &&
        !vm->compiler.in_type_lookahead)
        warn_tok(vm, site->attr_tok, CCCC_WARN_ATTRIBUTES,
                 "'%.*s' attribute ignored after the closing brace",
                 site->name_tok->len, site->name_tok->loc);
}

Token *attr_packed(VirtualMachine *vm, Token *tok, const AttrSite *site,
                   Type *ty, VarAttr *attr) {
    warn_ignored_after_brace(vm, site, ty);
    if (ty && site->allow_ty_align)
        ty->is_packed = true;
    if (attr) {
        attr->is_packed = true;
        if (site_is_cccc(site))
            attr->own_packed = site->name_tok;
    }
    return tok;
}

// Before a definition, `@packed` and `@aligned(N)` belong to its type and not
// to what it declares, unlike the other spellings.
static void take_lead_attrs(Type *ty, VarAttr *lead) {
    if (lead->own_packed) {
        ty->is_packed    = true;
        lead->is_packed  = false;
        lead->own_packed = NULL;
    }
    if (lead->own_align > ty->align)
        ty->align = lead->own_align;
    if (lead->own_align == lead->gnu_align)
        lead->gnu_align = 0;
    lead->own_align = 0;
}

void warn_unused_packed(VirtualMachine *vm, Token *packed) {
    if (packed && !vm->compiler.in_type_lookahead)
        warn_tok(vm, packed, CCCC_WARN_UNKNOWN_ATTRIBUTES,
                 "'%.*s' ignored: it applies to a member or to the definition "
                 "of a struct, union or enum",
                 packed->len, packed->loc);
}

// Two independent write targets: `ty` for the pre-tag/pointer-suffix
// position (aligns the type itself), and `attr->gnu_align` for declspec
// position. A GNU aligned(N) can only *raise* alignment (only `packed`
// lowers it), so this is a floor via max(), never an assignment; see
// effective_decl_align().
Token *attr_aligned(VirtualMachine *vm, Token *tok, const AttrSite *site,
                    Type *ty, VarAttr *attr) {
    // Bare `aligned` requests the maximum useful alignment, 16 on every ABI
    // this compiler targets.
    int align = 16;
    if (equal(tok, "(")) {
        tok   = skip(vm, tok, "(");
        align = alignment_expr(vm, &tok, tok);
        tok   = skip(vm, tok, ")");
    }
    warn_ignored_after_brace(vm, site, ty);
    if (ty && site->allow_ty_align) {
        ty->align = align;
    }
    if (attr && align > attr->gnu_align)
        attr->gnu_align = align;
    if (attr && site_is_cccc(site) && align > attr->own_align)
        attr->own_align = align;
    return tok;
}

// Bare `nonnull` marks every pointer parameter; the indexed form marks
// 1-based argument positions.
Token *attr_nonnull(VirtualMachine *vm, Token *tok, const AttrSite *site,
                    Type *ty, VarAttr *attr) {
    (void)site;
    bool     all  = true;
    uint64_t mask = 0;
    if (equal(tok, "(")) {
        tok = tok->next;
        all = false;
        if (!equal(tok, ")")) {
            for (;;) {
                int idx = const_int_expr(vm, &tok, tok);
                if (idx >= 1 && idx <= 64)
                    mask |= (1ULL << (idx - 1));
                if (!consume(vm, &tok, tok, ","))
                    break;
            }
        }
        tok = skip(vm, tok, ")");
    }
    if (is_func_type(ty)) {
        if (all)
            ty->nonnull_all = true;
        type_attrs_mut(vm, ty)->nonnull_mask |= mask;
    }
    if (attr) {
        if (all)
            attr->nonnull_all = true;
        attr->nonnull_mask |= mask;
    }
    return tok;
}

Token *attr_returns_nonnull(VirtualMachine *vm, Token *tok,
                            const AttrSite *site, Type *ty, VarAttr *attr) {
    (void)vm;
    (void)site;
    if (is_func_type(ty))
        ty->returns_nonnull = true;
    if (attr)
        attr->returns_nonnull = true;
    return tok;
}

// The last variadic argument must be a literal NULL; sentinel(N) allows N
// trailing non-sentinel arguments before it.
Token *attr_sentinel(VirtualMachine *vm, Token *tok, const AttrSite *site,
                     Type *ty, VarAttr *attr) {
    (void)site;
    int pos = 0;
    if (equal(tok, "(")) {
        tok = tok->next;
        pos = const_int_expr(vm, &tok, tok);
        tok = skip(vm, tok, ")");
    }
    if (is_func_type(ty)) {
        ty->is_sentinel                      = true;
        type_attrs_mut(vm, ty)->sentinel_pos = pos;
    }
    if (attr) {
        attr->is_sentinel  = true;
        attr->sentinel_pos = pos;
    }
    return tok;
}

// 1-based argument index(es) whose (product of) value(s) is the byte size of
// the object an allocator-shaped function returns; consulted by
// objsize_alloc_from_call.
Token *attr_alloc_size(VirtualMachine *vm, Token *tok, const AttrSite *site,
                       Type *ty, VarAttr *attr) {
    (void)site;
    int idx1 = 0, idx2 = 0;
    if (equal(tok, "(")) {
        tok  = tok->next;
        idx1 = const_int_expr(vm, &tok, tok);
        if (consume(vm, &tok, tok, ","))
            idx2 = const_int_expr(vm, &tok, tok);
        tok = skip(vm, tok, ")");
    }
    if (is_func_type(ty)) {
        type_attrs_mut(vm, ty)->alloc_size_idx  = idx1;
        type_attrs_mut(vm, ty)->alloc_size_idx2 = idx2;
    }
    if (attr) {
        attr->alloc_size_idx  = idx1;
        attr->alloc_size_idx2 = idx2;
    }
    return tok;
}

const DeallocAttr *merge_deallocs(VirtualMachine *vm, const DeallocAttr *list,
                                  const DeallocAttr *more) {
    for (; more; more = more->next) {
        const DeallocAttr *d = list;
        while (d && (d->fn != more->fn || d->pos != more->pos ||
                     (d->builtin && strcmp(d->builtin, more->builtin))))
            d = d->next;
        if (d)
            continue;
        DeallocAttr *copy =
            arena_alloc(&vm->compiler.parser_arena, sizeof(DeallocAttr));
        *copy      = *more;
        copy->next = (DeallocAttr *)list;
        list       = copy;
    }
    return list;
}

// Whether argument `pos` of `ty` can take the pointer to release.
static bool takes_pointer_at(Type *ty, int64_t pos) {
    if (ty->is_unprototyped)
        return pos >= 1;
    Type *param = ty->params;
    for (int64_t i = 1; param && i < pos; i++)
        param = param->next;
    return pos >= 1 && param && param->kind == TY_PTR;
}

// malloc(fn) and malloc(fn, pos), from after the `(`. `*use` stays NULL when
// the pair is dropped with a warning. It promises nothing about aliasing, so
// it is not `is_malloc`.
static Token *malloc_deallocator(VirtualMachine *vm, Token *tok,
                                 DeallocAttr **use) {
    if (tok->kind != TK_IDENT)
        error_tok(vm, tok, "expected function name in malloc attribute");
    Token  *fn_tok = tok, *pos_tok = tok;
    int64_t pos = 1;
    tok         = tok->next;
    if (consume(vm, &tok, tok, ",")) {
        pos_tok = tok;
        pos     = const_int_expr(vm, &tok, tok);
    }
    tok = skip(vm, tok, ")");
    if (vm->compiler.in_type_lookahead)
        return tok;

    VarScope *sc = find_var(vm, fn_tok);
    Obj      *fn = sc ? sc->var : NULL;
    bool builtin = !fn && cc_has_builtin(fn_tok->loc, (size_t)fn_tok->len);
    if (!builtin && (!fn || !fn->is_function))
        error_tok(vm, fn_tok, "malloc argument '%.*s' is not a function",
                  fn_tok->len, fn_tok->loc);
    if (fn && !takes_pointer_at(fn->ty, pos)) {
        warn_tok(vm, pos_tok, CCCC_WARN_ATTRIBUTES,
                 "'malloc' attribute ignored: argument %lld of '%s' is not a "
                 "pointer",
                 (long long)pos, obj_display_name(fn));
        return tok;
    }
    if (fn)
        fn->is_used = fn->is_root = true;
    *use  = arena_alloc(&vm->compiler.parser_arena, sizeof(DeallocAttr));
    **use = (DeallocAttr){
        .fn      = fn,
        .builtin = builtin ? arena_strndup(vm, fn_tok->loc, fn_tok->len) : NULL,
        .pos     = (int)pos,
    };
    return tok;
}

// Informational: not wired to nonnull inference (malloc can return NULL) or
// to any aliasing optimization.
Token *attr_malloc(VirtualMachine *vm, Token *tok, const AttrSite *site,
                   Type *ty, VarAttr *attr) {
    (void)site;
    if (equal(tok, "(") && equal(tok->next, ")")) {
        tok = tok->next->next;
    } else if (equal(tok, "(")) {
        DeallocAttr *use = NULL;
        tok              = malloc_deallocator(vm, tok->next, &use);
        if (use && is_func_type(ty))
            type_attrs_mut(vm, ty)->deallocs =
                merge_deallocs(vm, type_attrs(ty)->deallocs, use);
        if (use && attr)
            attr->deallocs = merge_deallocs(vm, attr->deallocs, use);
        return tok;
    }
    if (is_func_type(ty))
        ty->is_malloc = true;
    if (attr)
        attr->is_malloc = true;
    return tok;
}

static Token *ctor_dtor(VirtualMachine *vm, Token *tok, Type *ty, VarAttr *attr,
                        bool is_ctor) {
    int priority = CCCC_NO_INIT_PRIORITY;
    if (equal(tok, "(")) {
        tok      = skip(vm, tok, "(");
        priority = const_int_expr(vm, &tok, tok);
        tok      = skip(vm, tok, ")");
    }
    if (is_func_type(ty)) {
        if (is_ctor)
            ty->is_constructor = true;
        else
            ty->is_destructor = true;
        type_attrs_mut(vm, ty)->init_priority = priority;
    }
    if (attr) {
        if (is_ctor)
            attr->is_constructor = true;
        else
            attr->is_destructor = true;
        attr->init_priority = priority;
    }
    return tok;
}

Token *attr_constructor(VirtualMachine *vm, Token *tok, const AttrSite *site,
                        Type *ty, VarAttr *attr) {
    (void)site;
    return ctor_dtor(vm, tok, ty, attr, true);
}

Token *attr_destructor(VirtualMachine *vm, Token *tok, const AttrSite *site,
                       Type *ty, VarAttr *attr) {
    (void)site;
    return ctor_dtor(vm, tok, ty, attr, false);
}

// format(archetype, string-index, first-to-check)
Token *attr_format(VirtualMachine *vm, Token *tok, const AttrSite *site,
                   Type *ty, VarAttr *attr) {
    (void)site;
    if (!equal(tok, "("))
        return tok;
    tok = tok->next;
    if (tok->kind != TK_IDENT)
        error_tok(vm, tok, "expected a format archetype in format attribute");
    // Style 0 = no validation (known unchecked or unknown).
    int style = format_archetype_style(tok);
    if (style < 0) {
        style = 0;
        if (!vm->compiler.in_type_lookahead)
            warn_tok(vm, tok, CCCC_WARN_ATTRIBUTES,
                     "'%s' is an unrecognized format function type; "
                     "attribute not checked",
                     arena_strndup(vm, tok->loc, tok->len));
    }
    tok           = skip(vm, tok->next, ",");
    int fmt_idx   = const_int_expr(vm, &tok, tok);
    tok           = skip(vm, tok, ",");
    int first_arg = const_int_expr(vm, &tok, tok);
    tok           = skip(vm, tok, ")");
    if (is_func_type(ty)) {
        type_attrs_mut(vm, ty)->format_style         = style;
        type_attrs_mut(vm, ty)->format_string_index  = fmt_idx;
        type_attrs_mut(vm, ty)->format_fmt_first_arg = first_arg;
    }
    if (attr) {
        attr->format_style         = style;
        attr->format_string_index  = fmt_idx;
        attr->format_fmt_first_arg = first_arg;
    }
    return tok;
}

// error("msg") / warning("msg"): a diagnostic when the function is called and
// the call is not in a statically-dead branch (static_branch_value()).
static Token *diag_attr(VirtualMachine *vm, Token *tok, Type *ty, VarAttr *attr,
                        bool is_error, char *default_message) {
    char *message = default_message;
    if (equal(tok, "("))
        tok = skip_attr_args(tok, &message);
    if (!vm->compiler.in_type_lookahead) {
        if (ty) {
            if (is_error)
                type_attrs_mut(vm, ty)->attr_error_msg = message ? message : "";
            else
                type_attrs_mut(vm, ty)->attr_warning_msg =
                    message ? message : "";
        }
        if (attr) {
            if (is_error)
                attr->attr_error_msg = message ? message : "";
            else
                attr->attr_warning_msg = message ? message : "";
        }
        vm->compiler.saw_diag_attr = true;
    }
    return tok;
}

Token *attr_error(VirtualMachine *vm, Token *tok, const AttrSite *site,
                  Type *ty, VarAttr *attr) {
    (void)site;
    return diag_attr(vm, tok, ty, attr, true, NULL);
}

Token *attr_warning(VirtualMachine *vm, Token *tok, const AttrSite *site,
                    Type *ty, VarAttr *attr) {
    (void)site;
    return diag_attr(vm, tok, ty, attr, false, NULL);
}

// unavailable[("msg")]: an `error` attribute, so calling the function is an
// error unless the call sits in a statically-dead branch.
Token *attr_unavailable(VirtualMachine *vm, Token *tok, const AttrSite *site,
                        Type *ty, VarAttr *attr) {
    (void)site;
    return diag_attr(vm, tok, ty, attr, true, "function is unavailable");
}

// GNU equivalent of [[nodiscard]].
Token *attr_warn_unused_result(VirtualMachine *vm, Token *tok,
                               const AttrSite *site, Type *ty, VarAttr *attr) {
    apply_semantic_attr(vm, ty, attr, site->attr_tok, false, false, true, NULL);
    return tok;
}

Token *attr_unused(VirtualMachine *vm, Token *tok, const AttrSite *site,
                   Type *ty, VarAttr *attr) {
    apply_semantic_attr(vm, ty, attr, site->attr_tok, true, false, false, NULL);
    return skip_optional_args(tok);
}

Token *attr_deprecated(VirtualMachine *vm, Token *tok, const AttrSite *site,
                       Type *ty, VarAttr *attr) {
    char *message = NULL;
    if (equal(tok, "("))
        tok = skip_attr_args(tok, &message);
    apply_semantic_attr(vm, ty, attr, site->attr_tok, false, true, false,
                        message);
    return tok;
}

Token *attr_nodiscard(VirtualMachine *vm, Token *tok, const AttrSite *site,
                      Type *ty, VarAttr *attr) {
    (void)vm;
    char *message = NULL;
    if (equal(tok, "("))
        tok = skip_attr_args(tok, &message);
    if (ty)
        ty->is_nodiscard = true;
    if (attr) {
        attr->is_nodiscard = true;
        if (message)
            attr->nodiscard_msg = message;
        attr->attribute_tok = site->attr_tok;
    }
    return tok;
}

Token *attr_noreturn(VirtualMachine *vm, Token *tok, const AttrSite *site,
                     Type *ty, VarAttr *attr) {
    (void)vm;
    (void)site;
    if (ty)
        ty->is_noreturn = true;
    if (attr)
        attr->is_noreturn = true;
    return skip_optional_args(tok);
}

Token *attr_fallthrough(VirtualMachine *vm, Token *tok, const AttrSite *site,
                        Type *ty, VarAttr *attr) {
    (void)vm;
    (void)site;
    (void)ty;
    if (attr)
        attr->is_fallthrough = true;
    return skip_optional_args(tok);
}

// Parsed only.
Token *attr_no_unique_address(VirtualMachine *vm, Token *tok,
                              const AttrSite *site, Type *ty, VarAttr *attr) {
    (void)vm;
    (void)site;
    (void)ty;
    (void)attr;
    return skip_optional_args(tok);
}

Token *attr_pure(VirtualMachine *vm, Token *tok, const AttrSite *site, Type *ty,
                 VarAttr *attr) {
    (void)vm;
    if (ty)
        ty->is_pure = true;
    if (attr) {
        attr->is_pure  = true;
        attr->pure_tok = site->attr_tok;
    }
    return skip_optional_args(tok);
}

Token *attr_const(VirtualMachine *vm, Token *tok, const AttrSite *site,
                  Type *ty, VarAttr *attr) {
    (void)vm;
    if (ty)
        ty->is_func_const = true;
    if (attr) {
        attr->is_func_const = true;
        attr->pure_tok      = site->attr_tok;
    }
    return skip_optional_args(tok);
}

// unsequenced and reproducible: recognized with no effect. As in gcc, an unused
// call is kept, and `[[ ]]` is taken only after a function declarator.
Token *attr_function_property(VirtualMachine *vm, Token *tok,
                              const AttrSite *site, Type *ty, VarAttr *attr) {
    (void)ty;
    if (site->c23 && !(attr && attr->after_fn_declarator) &&
        !vm->compiler.in_type_lookahead)
        warn_tok(vm, site->attr_tok, CCCC_WARN_ATTRIBUTES,
                 "'%.*s' attribute ignored: write it after the function's "
                 "parameter list",
                 site->name_tok->len, site->name_tok->loc);
    return skip_optional_args(tok);
}

Token *attr_gnu_inline(VirtualMachine *vm, Token *tok, const AttrSite *site,
                       Type *ty, VarAttr *attr) {
    (void)vm;
    (void)site;
    if (ty)
        ty->is_gnu_inline = true;
    if (attr)
        attr->is_gnu_inline = true;
    return skip_optional_args(tok);
}

Token *attr_designated_init(VirtualMachine *vm, Token *tok,
                            const AttrSite *site, Type *ty, VarAttr *attr) {
    (void)vm;
    (void)site;
    (void)attr;
    if (ty)
        ty->designated_init = true;
    return skip_optional_args(tok);
}

Token *attr_operator(VirtualMachine *vm, Token *tok, const AttrSite *site,
                     Type *ty, VarAttr *attr) {
    (void)ty;
    if (vm->compiler.in_type_lookahead)
        return skip_optional_args(tok);
    return cc_parse_operator_attr(vm, tok, site, attr);
}

// Whether `tok` opens an argument list holding only a word `handler` declares.
static bool is_declared_word(const MacroFn *handler, Token *tok) {
    if (!equal(tok, "(") || tok->next->kind != TK_IDENT ||
        !equal(tok->next->next, ")"))
        return false;
    for (int i = 0; i < handler->attribute_names.len; i++) {
        const char *key = handler->attribute_names.data[i];
        if (!strncmp(key, "word ", 5) && equal(tok->next, key + 5))
            return true;
    }
    return false;
}

// A bare word reaches its handler as a string of that word.
static Node *bare_word_arg(VirtualMachine *vm, Token *word) {
    Obj  *var  = new_string_literal(vm, arena_strndup(vm, word->loc, word->len),
                                    array_of(vm, ty_char, word->len + 1));
    Node *node = new_var_node(vm, var, word);
    add_type(vm, node);
    return node;
}

// Applies one attribute, whatever its spelling, to `ty` and/or `attr`.
// `tok` is the token after the name; the token after the attribute is
// returned.
static Token *apply_attr(VirtualMachine *vm, Token *tok, const AttrSite *site,
                         Type *ty, VarAttr *attr) {
    Token         *attr_tok = site->attr_tok;
    Token         *name_tok = site->name_tok;
    const AttrDef *def      = lookup_attr(name_tok->loc, name_tok->len);

    // Applied to the whole declaration before it is parsed, which leaves the
    // attribute itself marked. An unmarked one is where nothing applies it.
    bool        on     = false;
    const char *region = cc_region_attr(vm, site->ns, name_tok, &on);
    if (region) {
        if (!vm->compiler.in_type_lookahead &&
            cc_region_on(name_tok, region) != on)
            error_tok(vm, name_tok,
                      "'%.*s' applies to a declaration or a block",
                      name_tok->len, name_tok->loc);
        return skip_optional_args(tok);
    }

    // A handler owns its namespace and name, so it comes before the registry,
    // which may know the name in other namespaces.
    MacroFn *handler = find_attribute_macro(vm, site->ns, name_tok);
    if (handler && attr_handler_has(handler, "tokens")) {
        CustomAttrUse *use =
            record_custom_attr(vm, ty, attr, site->ns, name_tok, NULL, 0, NULL);
        if (use && equal(tok, "("))
            use->raw = copy_attr_tokens(vm, tok);
        if (use)
            use->is_default = cc_is_default_handler(handler);
        return skip_optional_args(tok);
    }
    if (handler) {
        Node *args      = NULL;
        int   arg_count = 0;
        Token *args_tok = NULL;
        if (!vm->compiler.in_type_lookahead && is_declared_word(handler, tok)) {
            args      = bare_word_arg(vm, tok->next);
            arg_count = 1;
            tok       = tok->next->next->next;
        } else if (equal(tok, "(") && vm->compiler.defer_attr_args &&
            !vm->compiler.in_type_lookahead) {
            args_tok = tok;
            tok      = skip_optional_args(tok);
        } else if (equal(tok, "(")) {
            tok = parse_custom_attr_args(vm, name_tok, tok, &args, &arg_count);
        }
        record_custom_attr(vm, ty, attr, site->ns, name_tok, args, arg_count,
                           args_tok);
        return tok;
    }

    if (def && site->c23 &&
        !attr_in_ns(def, site->ns ? site->ns->loc : NULL,
                    site->ns ? (size_t)site->ns->len : 0)) {
        if (!vm->compiler.in_type_lookahead) {
            int         len = name_tok->len;
            const char *nm  = name_tok->loc;
            if (!attr_has_c23_spelling(def))
                warn_tok(vm, attr_tok, CCCC_WARN_UNKNOWN_ATTRIBUTES,
                         "'%.*s' has no [[ ]] spelling; write "
                         "__attribute__((%.*s))",
                         len, nm, len, nm);
            else if (site->ns)
                warn_tok(vm, attr_tok, CCCC_WARN_UNKNOWN_ATTRIBUTES,
                         "'%.*s' is not a '%.*s' attribute; write [[%s%.*s]]",
                         len, nm, site->ns->len, site->ns->loc,
                         attr_spelling_ns(def), len, nm);
            else
                warn_tok(vm, attr_tok, CCCC_WARN_UNKNOWN_ATTRIBUTES,
                         "'%.*s' is not a standard attribute; write [[%s%.*s]]",
                         len, nm, attr_spelling_ns(def), len, nm);
        }
        return skip_optional_args(tok);
    }

    if (def && def->apply) {
        AttrSite resolved = *site;
        resolved.def      = def;
        tok               = def->apply(vm, tok, &resolved, ty, attr);
        // GCC and Clang accept an empty argument list on an attribute that
        // takes no arguments (`__malloc__()`); a handler with nothing to read
        // leaves the parens for the caller. The macOS SDK's <xpc/base.h>
        // spells every zero-argument XPC attribute that way.
        if (equal(tok, "(") && tok->next && equal(tok->next, ")"))
            tok = tok->next->next;
        return tok;
    }

    // Registered by the preprocessor's emit-block scan; the tokens stay.
    if (def && !def->apply &&
        (def->marker == ATTR_MARK_TEST || def->marker == ATTR_MARK_BUILD ||
         def->marker == ATTR_MARK_TEST_SETUP ||
         def->marker == ATTR_MARK_TEST_TEARDOWN) &&
        site->ns)
        return skip_optional_args(tok);

    tok = skip_optional_args(tok);

    if ((name_tok->kind == TK_IDENT || site_is_cccc(site)) &&
        !vm->compiler.in_type_lookahead) {
        // An unmodelled vendor attribute may change layout or representation.
        if (!def && attr_is_vendor_spelling(
                        site->c23, site->ns ? site->ns->loc : NULL,
                        site->ns ? (size_t)site->ns->len : 0)) {
            // A runtime function comptime code calls; its own compile reports.
            if (site_is_cccc(site) &&
                (vm->compiler.comptime.quiet_splice ||
                 declared_attribute_macro(vm, site->ns, name_tok)))
                return tok;
            if (site_is_cccc(site) && equal(name_tok, "default"))
                error_tok(vm, name_tok,
                          "@default needs #include <cccc/arguments.h>");
            if (site_is_cccc(site))
                error_tok(vm, name_tok,
                          "unknown attribute '%.*s': cccc has none of that "
                          "name, and no included library or handler adds it",
                          name_tok->len, name_tok->loc);
            error_tok(vm, attr_tok, "'%.*s' is not supported", name_tok->len,
                      name_tok->loc);
            return tok;
        }
        bool known = site->quiet_if_known &&
                     cc_has_attribute(name_tok->loc, name_tok->len);
        if (!known)
            warn_tok(
                vm, attr_tok, CCCC_WARN_ATTRIBUTES,
                "unknown attribute '%.*s' ignored",
                (int)(name_tok->loc + name_tok->len - site->shown_tok->loc),
                site->shown_tok->loc);
    }
    return tok;
}

// attribute = ("__attribute__" "(" "(" attribute-list ")" ")")*
Token *attribute_list(VirtualMachine *vm, Token *tok, Type *ty, VarAttr *attr) {
    while (consume(vm, &tok, tok, "__attribute__")) {
        tok        = skip(vm, tok, "(");
        tok        = skip(vm, tok, "(");

        bool first = true;

        while (!consume(vm, &tok, tok, ")")) {
            if (!first)
                tok = skip(vm, tok, ",");
            first         = false;

            AttrSite site = {.attr_tok       = tok,
                             .name_tok       = tok,
                             .shown_tok      = tok,
                             .quiet_if_known = true,
                             .allow_ty_align = true};
            tok           = apply_attr(vm, tok->next, &site, ty, attr);
        }

        tok = skip(vm, tok, ")");
    }

    return tok;
}

// c23-attribute = ("[[" attribute-list "]]")*
// `allow_ty_align` distinguishes the two struct_union_decl call
// sites that pass a real `ty` -- verified against gcc-16: GNU-syntax
// `struct S { ... } __attribute__((aligned(16)));` after the closing brace
// *does* raise the struct's alignment, but the C23 spelling
// `struct S { ... } [[gnu::aligned(16)]];` in that same trailing position
// does not (silently ignored; `[[gnu::packed]]` there gets an actual
// -Wattributes warning from gcc). Every other call site either passes
// ty==NULL (declspec/declarator/label position, where `attr` is the real
// target) or is the struct/union pre-tag position and pointer-suffix
// position, both of which gcc *does* honor -- so those pass true.
Token *c23_attribute_list_ex(VirtualMachine *vm, Token *tok, Type *ty,
                             VarAttr *attr, bool allow_ty_align) {
    while (equal(tok, "[") && equal(tok->next, "[")) {
        if (vm->compiler.c_std < CCCC_STD_C23 &&
            !vm->compiler.in_type_lookahead)
            warn_tok(vm, tok, CCCC_WARN_PEDANTIC,
                     "'[[...]]' attributes are a C23 extension");
        tok        = tok->next->next; // Skip [[

        bool first = true;

        while (!equal(tok, "]")) {
            if (!first)
                tok = skip(vm, tok, ",");
            first = false;

            if (tok->kind != TK_IDENT && !equal(tok, "_Noreturn"))
                error_tok(vm, tok, "expected attribute name");

            AttrSite site = {.attr_tok       = tok,
                             .name_tok       = tok,
                             .c23            = true,
                             .allow_ty_align = allow_ty_align};
            Token   *ns   = NULL;
            if (equal(tok->next, ":") && equal(tok->next->next, ":") &&
                (tok->next->next->next->kind == TK_IDENT ||
                 tok->next->next->next->kind == TK_KEYWORD)) {
                ns            = tok;
                site.ns       = ns;
                site.name_tok = tok->next->next->next;
            }
            bool ours           = ns && equal(ns, "cccc");
            // Only gcc's own spelling has gcc's rule for the closing brace.
            site.allow_ty_align |= ours;
            site.quiet_if_known = ns && !ours;
            site.shown_tok =
                ns && !ours && !equal(ns, "gnu") && !equal(ns, "__gnu__")
                    ? ns
                    : site.name_tok;
            tok = apply_attr(vm, site.name_tok->next, &site, ty, attr);
        }

        tok = skip(vm, tok, "]");
        tok = skip(vm, tok, "]");
    }

    return tok;
}

Token *c23_attribute_list(VirtualMachine *vm, Token *tok, Type *ty,
                          VarAttr *attr) {
    return c23_attribute_list_ex(vm, tok, ty, attr, /*allow_ty_align=*/true);
}

// struct-union-decl = attribute? ident? ("{" struct-members)?
//
// is_definition reports whether this call parsed a `{ ... }` member-list
// (a genuine definition) as opposed to a bare reference/forward-declaration
// to an existing or not-yet-defined tag. struct_decl/union_decl use it to
// avoid re-running install_tag_definition on every *reference* to a tag, which
// would recompute member offsets on an already-complete type.
static Type *struct_union_decl(VirtualMachine *vm, Token **rest, Token *tok,
                               TypeKind kind, bool *is_definition,
                               bool bare_decl, VarAttr *lead) {
    *is_definition = false;
    Type *ty       = struct_type(vm);
    ty->kind       = kind;
    // the #pragma pack(N) alignment cap in effect at the
    // struct/union keyword, stamped by the preprocessor onto every token
    // (src/core/preprocess.c). `tok` here is the token immediately after that
    // keyword; no pragma can appear between the keyword and this token, so
    // its stamp is identical to the keyword's own.
    ty->pack_align = tok_state(tok)->pack_align;
    for (;;) {
        Token *before = tok;
        tok           = attribute_list(vm, tok, ty, NULL);
        tok           = c23_attribute_list(vm, tok, ty, NULL);
        if (equal(tok, "__declspec") && equal(tok->next, "(")) {
            Token  *end  = skip_optional_args(tok->next);
            VarAttr spec = {.opaque = type_attrs(ty)->declspec};
            if (!vm->compiler.in_type_lookahead) {
                add_opaque(vm, &spec, "", tok, end, "");
                type_attrs_mut(vm, ty)->declspec = spec.opaque;
            }
            tok = end;
        }
        if (tok == before)
            break;
    }

    // Read a tag.
    Token *tag = NULL;
    if (tok->kind == TK_IDENT) {
        tag            = tok;
        type_agg_mut(vm, ty)->struct_tag = tag;
        tok            = tok->next;
    }

    if (tag && !equal(tok, "{")) {
        *rest     = tok;

        Type *ty2 = bare_decl && equal(tok, ";")
                        ? find_tag_in_current_scope(vm, tag)
                        : find_tag(vm, tag);
        if (ty2) {
            if (ty2->kind != kind)
                error_tok(vm, tag, "tag redeclared as different kind");
            if (ty2->is_deprecated)
                warn_deprecated_use(vm, tag, get_ident(vm, tag),
                                    type_attrs(ty2)->deprecated_msg);
            return ty2->is_deprecated ? type_after_deprecated_use(vm, ty2)
                                      : ty2;
        }

        ty->size = -1;
        mark_block_scope(vm, ty);
        push_tag_scope(vm, tag, ty);
        return ty;
    }

    Token *body = tok;
    tok         = skip(vm, tok, "{");
    install_spliced_tag(vm, body, tag, kind);
    take_lead_attrs(ty, lead);

    // Construct a struct object.
    mark_block_scope(vm, ty);
    struct_members(vm, &tok, tok, ty);
    // The list it is in resolves them once it knows whether this is an
    // anonymous member, which can name the members around it.
    if (!lead->in_member_list)
        resolve_member_attr_args(vm, type_agg(ty)->members);
    vm->compiler.agg_body = body;
    tok = attribute_list(vm, tok, ty, NULL);
    // unlike the GNU spelling (still handled above), gcc does not
    // apply a trailing [[gnu::aligned(N)]]/[[gnu::packed]] here -- see
    // c23_attribute_list_ex()'s comment.
    *rest          = c23_attribute_list_ex(vm, tok, ty, NULL,
                                           /*allow_ty_align=*/false);
    *is_definition = true;
    return ty;
}

// whether an *unnamed* bit-field contributes
// its declared type's alignment (and, for a union, its size) to the
// enclosing aggregate is not a gcc-vs-clang split as originally
// concluded -- it is the real AAPCS64 rule, true on AArch64 everywhere
// *except* Darwin. Measured directly (gcc-16/clang, both `struct{char c;
// int:0; char d;}` and `struct{char c; int:3; char d;}`, both compilers):
// x86_64 (any OS) and macOS/arm64 clang all agree at 5/1 and 3/1
// (unnamed bit-fields contribute nothing); Linux/aarch64 (both compiler
// families) gives 8/4 and 4/4 (they contribute, matching a *named*
// bit-field of the same width exactly). macOS/arm64 gcc-16 alone gives
// 8/4 and 4/4 too -- gcc simply never implemented Apple's AAPCS64
// deviation there (`targetm.align_anon_bitfields()` is unconditionally
// true for the whole AArch64 target in gcc, Darwin included), so it is
// the one WONT_FIX outlier, not a second axis. Since a native build shells out
// to the real host `cc` (clang on Darwin, gcc-or-clang elsewhere) and this
// project's own reference target is that host, follow the true ABI rather
// than either compiler family uniformly. A *named* bit-field of any width
// is unaffected on every target (verified 4/4 everywhere) and is not
// gated by this.
#if defined(__aarch64__) && !defined(__APPLE__)
#define CCCC_ALIGN_ANON_BITFIELDS 1
#else
#define CCCC_ALIGN_ANON_BITFIELDS 0
#endif

// struct-decl = struct-union-decl
static Type *struct_decl(VirtualMachine *vm, Token **rest, Token *tok,
                         bool bare_decl, VarAttr *lead, bool *defined) {
    bool  is_definition = false;
    Type *ty =
        struct_union_decl(vm, rest, tok, TY_STRUCT, &is_definition, bare_decl,
                          lead);
    *defined = is_definition;

    if (ty->size < 0)
        return ty;

    // A bare reference to an already-complete tag (not a `{ ... }`
    // definition) -- nothing new to install. Re-running the block below
    // would needlessly recompute member offsets.
    if (!is_definition)
        return ty;

    // Assign offsets within the struct to members.
    int bits = 0;

    for (Member *mem = type_agg(ty)->members; mem; mem = mem->next) {
        if (mem->is_bitfield && mem->bit_width == 0) {
            // Zero-width anonymous bitfield has a special meaning: it forces
            // the next member onto a fresh storage unit -- this part is
            // universal, unconditional. Whether it *also* raises the
            // struct's own alignment to its declared type's is the
            // CCCC_ALIGN_ANON_BITFIELDS arch split above (see its comment):
            // true under real AAPCS64, false on x86_64 and Darwin/arm64,
            // and (unlike a plain unnamed member) this survives BOTH
            // `packed` and `#pragma pack(N)` wherever it applies at all
            // (`#pragma pack(1) struct{char c; int:0; char d;}` is 8/4 on
            // Linux/aarch64, not capped to 1/1 or 2/1).
            bits        = align_to(bits, bitfield_align(ty, mem) * 8);
            mem->offset = bits / 8; // no container: only where it splits
            if (CCCC_ALIGN_ANON_BITFIELDS && ty->align < mem->align)
                ty->align = mem->align;
        } else if (mem->is_bitfield) {
            place_bitfield(ty, mem, &bits);

            // clang/gcc round a bitfield struct's size/alignment up to
            // cover the declared member type's own storage unit -- an
            // "int f : 5" reserves a full 4-byte int-sized slot, not just the
            // 5 bits actually used, even though the standard treats this as
            // implementation-defined rather than mandatory. cccc's member
            // *offsets* and bit packing above are already correct; only this
            // struct-level rounding was missing, silently under-allocating
            // every bitfield struct relative to every real-world ABI this
            // project targets (confirmed: `a native build`/`-m` then emits a
            // `sizeof`-folded `malloc()` call too small for the struct the
            // host compiler itself lays out, a real heap overflow, not a
            // cosmetic-only mismatch).
            //
            // a nonzero-width bit-field's declared type's natural
            // alignment contributes to the struct's own alignment, same as
            // an ordinary member -- true for a *named* bit-field on every
            // target. For an *unnamed* one, this is the same
            // CCCC_ALIGN_ANON_BITFIELDS arch split as the width-0 arm above
            // (follow-up): `struct{char c; int:3; char d;}` is 4/4
            // under real AAPCS64 (matching a named `int x:3` exactly) and
            // 3/1 everywhere else (x86_64, Darwin/arm64 clang) -- verified
            // both compiler families agree on both sides. Suppressed by
            // `packed` and capped by `#pragma pack(N)` the same way as an
            // ordinary member, wherever it contributes at all (verified:
            // under `#pragma pack(1)` the struct is 3/1 even on Linux/
            // aarch64). Width-0 is NOT the same rule -- it contributes
            // unconditionally on the targets where it contributes at all,
            // even under `packed`/`pack(N)`; see the width-0 arm above.
            //
            // an *explicit* aligned(N) on a bit-field always raises
            // ty->align and survives `packed` (like non-bit-field
            // case) -- for a *named* bit-field, on every target (verified:
            // `struct { char a; int x : 5 __attribute__((aligned(16))); int
            // c; }` is 32/16 under both gcc and clang, every arch). For an
            // *unnamed* one it is gated exactly like the implicit case
            // above: `struct { char a; int : 5 __attribute__((aligned(16)));
            // int c; }` is 32/16 only under real AAPCS64 (and macOS/arm64
            // gcc-16's WONT_FIX outlier), 24/4 everywhere else -- verified
            // directly, both compiler families, all three architectures.
            int contributed = bitfield_align(ty, mem);
            if (ty->align < contributed &&
                (mem->name || CCCC_ALIGN_ANON_BITFIELDS))
                ty->align = contributed;
        } else {
            // `packed` only suppresses a member's *implicit* (natural)
            // alignment -- an *explicit* aligned(N)/_Alignas(N) request on
            // the member's own declarator still applies (verified against
            // gcc-16/clang: __attribute__((packed)) struct { char a; int b
            // __attribute__((aligned(16))); } places b at offset 16, not 1).
            // mem->align alone can't distinguish the two cases (an explicit
            // request equal to the member's natural alignment looks
            // identical to no request at all), so use mem->explicit_align
            // under packed instead.
            int mem_align = packed_member_align(ty, mem);

            // this align_to must run even for a flexible array
            // member. It used to be skipped for one ("FAMs don't get
            // padding *before* them"), but that conflated two different
            // things: a FAM's *implicit* natural-alignment padding (which
            // real structs do skip, since a FAM never has storage of its
            // own to pad up to) versus simply rounding `bits` up to a whole
            // byte when it's sitting mid-byte after a bit-field run --
            // which every member, FAM or not, still needs. Skipping the
            // whole call left a mid-byte `bits` for align_down()/`/ 8`
            // below to truncate instead of round up, overlapping the FAM
            // with the bit-field run's own storage. Verified against
            // gcc-16: `struct __attribute__((packed)) { char a; int b : 5;
            // int c; }` (not even a FAM) places `c` at offset 2, and
            // `struct { char a; int b : 5; long c[]; }` places its FAM `c`
            // at offset 8 -- cccc previously computed 1 for both. Since a
            // FAM's mem_align already always feeds ty->align below
            // regardless of this branch, rounding `bits` up here for a FAM
            // is exactly "round to a whole byte" (mem_align 1 under
            // packed) or "round to natural alignment" (unpacked) -- not new
            // padding *before* the FAM's declared position, just correcting
            // the byte truncation. sizeof is unaffected either way: it was
            // already computed from ty->align, not from this align_to()
            // call.
            bits         = align_to(bits, mem_align * 8);
            mem->offset  = bits / 8;
            bits        += mem->ty->size * 8;

            // Update struct alignment (including for flexible arrays, for final
            // size padding)
            if (ty->align < mem_align)
                ty->align = mem_align;
        }
    }

    ty->size = align_to(bits, ty->align * 8) / 8;
    return install_body_tag(vm, vm->compiler.agg_body, type_agg(ty)->struct_tag,
                            ty, "struct");
}

// union-decl = struct-union-decl
static Type *union_decl(VirtualMachine *vm, Token **rest, Token *tok,
                        bool bare_decl, VarAttr *lead, bool *defined) {
    bool  is_definition = false;
    Type *ty =
        struct_union_decl(vm, rest, tok, TY_UNION, &is_definition, bare_decl,
                          lead);
    *defined = is_definition;

    if (ty->size < 0)
        return ty;

    // See the matching comment in struct_decl above.
    if (!is_definition)
        return ty;

    // If union, we don't have to assign offsets because they
    // are already initialized to zero. We need to compute the
    // alignment and the size though.
    //
    // An unnamed bit-field adds to the size everywhere, and to the alignment
    // only where CCCC_ALIGN_ANON_BITFIELDS says so, as in struct_decl. Under
    // packed only an explicit aligned(N)/_Alignas(N) request raises the
    // alignment (as gcc-16/clang).
    for (Member *mem = type_agg(ty)->members; mem; mem = mem->next) {
        int mem_align = mem->is_bitfield ? bitfield_align(ty, mem)
                                         : packed_member_align(ty, mem);
        int size      = mem->ty->size;
        if (mem->is_bitfield) {
            int bits = 0;
            place_bitfield(ty, mem, &bits);
            size = bitfield_span(mem);
        }
        if (ty->align < mem_align &&
            (!mem->is_bitfield || mem->name || CCCC_ALIGN_ANON_BITFIELDS))
            ty->align = mem_align;
        if (ty->size < size)
            ty->size = size;
    }
    ty->size = align_to(ty->size, ty->align);
    if (ty->is_transparent_union)
        make_transparent_union(vm, ty, tok);
    return install_body_tag(vm, vm->compiler.agg_body, type_agg(ty)->struct_tag,
                            ty, "union");
}

// Find a struct member by name.
Member *get_struct_member(Type *ty, Token *tok) {
    for (Member *mem = type_agg(ty)->members; mem; mem = mem->next) {
        // Anonymous struct member
        if ((mem->ty->kind == TY_STRUCT || mem->ty->kind == TY_UNION) &&
            !mem->name) {
            if (get_struct_member(mem->ty, tok))
                return mem;
            continue;
        }

        // Pre-existing bug (unrelated to, found and fixed while
        // testing them): an unnamed bit-field (`int : 5;`) is neither named
        // nor an anonymous struct/union, so it fell through to the "regular
        // struct member" branch below and dereferenced a NULL mem->name --
        // a crash on *any* member lookup that had to scan past it, not just
        // one that (mis)matched it. Skip it like the width-0 case already
        // implicitly is (it's pure padding, never a lookup target).
        if (!mem->name)
            continue;

        // Regular struct member
        if (mem->name->len == tok->len &&
            !strncmp(mem->name->loc, tok->loc, tok->len))
            return mem;
    }
    return NULL;
}
