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

 This file was original part of chibicc by Rui Ueyama (MIT)
 https://github.com/rui314/chibicc
*/

#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"
#include "host.h"
#include "parse_internal.h"

// Type sizes now match standard C sizes with proper VM instruction support:
// char=1, short=2, int=4, long=8
Type *ty_void      = &(Type){TY_VOID, 1, 1};
Type *ty_bool      = &(Type){TY_BOOL, 1, 1};
Type *ty_nullptr_t = &(Type){TY_NULLPTR_T, 8, 8, true};

Type *ty_char      = &(Type){TY_CHAR, 1, 1};
Type *ty_short     = &(Type){TY_SHORT, 2, 2};
Type *ty_int       = &(Type){TY_INT, 4, 4};
Type *ty_long      = &(Type){TY_LONG, 8, 8};

Type *ty_uchar     = &(Type){TY_CHAR, 1, 1, true};
Type *ty_schar     = &(Type){TY_CHAR, 1, 1, .is_signed_char = true};
Type *ty_ushort    = &(Type){TY_SHORT, 2, 2, true};
Type *ty_uint      = &(Type){TY_INT, 4, 4, true};
Type *ty_ulong     = &(Type){TY_LONG, 8, 8, true};
// wchar_t, as in include/stddef.h.
#if defined(__linux__) && defined(__aarch64__)
Type *ty_wchar = &(Type){TY_INT, 4, 4, true};
#else
Type *ty_wchar = &(Type){TY_INT, 4, 4};
#endif

// Same size as ty_long/ty_ulong (TY_LONG, 8/8), distinct by is_long_long.
Type *ty_llong = &(Type){TY_LONG, 8, 8, .is_long_long = true};
Type *ty_ullong =
    &(Type){TY_LONG, 8, 8, .is_unsigned = true, .is_long_long = true};

Type *ty_float  = &(Type){TY_FLOAT, 4, 4};
Type *ty_double = &(Type){TY_DOUBLE, 8, 8};

// `long double`'s size/align is NOT the same across every supported
// platform, unlike every other scalar type declared in this file. On macOS
// arm64 `long double` IS `double` (8/8, verified against gcc-16 and clang);
// macOS x86_64 and Linux x86_64 give it the 80-bit x87 extended format
// (16/16 storage) and Linux aarch64 gives it IEEE binary128 (16/16) -- three
// different *representations* that happen to share a size, which is why only
// the size/align constant is branched here, not anything about how the VM
// computes with it (the VM still always models long double arithmetic as a
// plain 64-bit double on every platform -- a separate, pre-existing
// precision gap tracked by, not introduced or fixed by this). Before
// this fix the hardcoded 16/16 was silently wrong on macOS arm64 only,
// reproduced as a real out-of-bounds write on every folded long-double
// stride/offset under a native build/-m.
#if defined(__APPLE__) && defined(__aarch64__)
Type *ty_ldouble = &(Type){TY_LDOUBLE, 8, 8};
#else
Type *ty_ldouble = &(Type){TY_LDOUBLE, 16, 16};
#endif

Type *ty_fcomplex = &(Type){
    .kind = TY_COMPLEX, .size = 8, .align = 4, .base = &(Type){TY_FLOAT, 4, 4}};
Type *ty_dcomplex = &(Type){.kind  = TY_COMPLEX,
                            .size  = 16,
                            .align = 8,
                            .base  = &(Type){TY_DOUBLE, 8, 8}};
// mirrors ty_ldouble's platform split -- a long double _Complex is
// two long doubles back to back, so its size/align/base all move together.
#if defined(__APPLE__) && defined(__aarch64__)
Type *ty_ldcomplex = &(Type){.kind  = TY_COMPLEX,
                             .size  = 16,
                             .align = 8,
                             .base  = &(Type){TY_LDOUBLE, 8, 8}};
#else
Type *ty_ldcomplex = &(Type){.kind  = TY_COMPLEX,
                             .size  = 32,
                             .align = 16,
                             .base  = &(Type){TY_LDOUBLE, 16, 16}};
#endif

// C23 decimal floating-point. Declarations, sizeof, struct layout, literals
// and arithmetic type-check and lower to a native build/-m/--lowered output;
// the VM does not run them and nothing is folded.
Type *ty_decimal32  = &(Type){.kind = TY_DECIMAL32, .size = 4, .align = 4};
Type *ty_decimal64  = &(Type){.kind = TY_DECIMAL64, .size = 8, .align = 8};
Type *ty_decimal128 = &(Type){.kind = TY_DECIMAL128, .size = 16, .align = 16};

Type       *ty_float16    = &(Type){.kind = TY_FLOAT16, .size = 2, .align = 2};

static Type ty_error_obj = {TY_ERROR, 0, 1};
Type       *ty_error     = &ty_error_obj;

static Type ty_comptime_obj = {TY_COMPTIME, 0, 1};
Type       *ty_comptime     = &ty_comptime_obj;

// C23 auto type-inference sentinel; never reaches codegen
static Type ty_auto_obj = {TY_AUTO, 0, 0};
Type       *ty_auto     = &ty_auto_obj;


static Type *new_type(VirtualMachine *vm, TypeKind kind, int size, int align) {
    Type *ty = arena_alloc(&vm->compiler.parser_arena, sizeof(Type));
    memset(ty, 0, sizeof(Type));
    ty->kind  = kind;
    ty->size  = size;
    ty->align = align;
    return ty;
}

// C23 _BitInt(N): bit-precise integer type, N in [1,65535] (BITINT_MAXWIDTH).
// Container is the smallest of {1,2,4,8} bytes covering N bits for N<=64.
// N>64 uses multi-word (address-based) storage; see src/stdlib/wide_bitint.c.
// Values are truncated to N bits after arithmetic via mask/shift.
Type *bitint_type(VirtualMachine *vm, Token *tok, int width, bool is_unsigned) {
    if (width < 1)
        error_tok(vm, tok, "_BitInt width must be at least 1, got %d", width);
    if (!is_unsigned && width < 2)
        error_tok(
            vm, tok,
            "signed _BitInt requires at least 2 bits (sign + value), got %d",
            width);
    if (width > 65535)
        error_tok(vm, tok,
                  "_BitInt width %d exceeds maximum 65535 (BITINT_MAXWIDTH)",
                  width);

    int sz;
    if (width <= 8)
        sz = 1;
    else if (width <= 16)
        sz = 2;
    else if (width <= 32)
        sz = 4;
    else if (width <= 64)
        sz = 8;
    else
        sz = (width + 63) / 64 * 8; // ceil to 8-byte word boundary
    // alignment for the sz>8 containers. clang/gcc are NOT
    // self-consistent across targets here, so "match clang" cannot be the
    // rule -- verified via _Static_assert cross-checks (Homebrew clang 22
    // darwin + Ubuntu clang 18 linux, all four supported host targets):
    //   target            _BitInt(65..128) align   __int128 align
    //   x86_64 (any OS)   8                        16
    //   aarch64 (any OS)  16                       16
    // The rule adopted instead: match the layout of the C that cccc itself
    // *emits*. serialize_type.c's TY_BITINT arm lowers every 16-byte container
    // (whether spelled _BitInt(65..128) or __int128) to host __int128 /
    // unsigned __int128 on every target -- the only size==16 emission path,
    // confirmed no native_resolve_std_ladder rung passes _BitInt(N) through
    // directly. So giving every 16-byte container align 16 here keeps
    // parse-time sizeof/_Alignof (folded at guest parse time, e.g. into a
    // malloc argument -- see) matching what a native build/-m's host
    // compiler actually lays out on all four targets, closing the VM<->
    // native split that was whole failure mode. The cost is a
    // deliberate divergence from clang's own native _BitInt(65..128) on
    // x86_64 (align 8 there); __int128 -- the spelling that actually shows
    // up in real code and FFI-visible layouts -- is correct everywhere.
    // sz>16 (N>128) stays at 8: sizeof(_BitInt(129))==24 and 24%16!=0, so
    // 16-alignment isn't representable without inventing size padding that
    // would break the word-count assumptions in src/stdlib/wide_bitint.c.
    // No host compiler defines _BitInt(N>128) on any supported target
    // anyway, so there's nothing to match.
    int al;
    if (sz <= 8)
        al = sz;
    else if (sz == 16)
        al = 16;
    else
        al = 8;
    Type *ty        = new_type(vm, TY_BITINT, sz, al);
    ty->is_unsigned = is_unsigned;
    ty->bit_width   = width;
    return ty;
}

bool is_integer(Type *ty) {
    if (!ty)
        return false;
    TypeKind k = ty->kind;
    return k == TY_BOOL || k == TY_CHAR || k == TY_SHORT || k == TY_INT ||
           k == TY_LONG || k == TY_ENUM || k == TY_BITINT;
}

// A _Bool bit-field zero-extends even though ty_bool is not is_unsigned.
bool bitfield_is_unsigned(Type *ty) {
    return ty->is_unsigned || ty->kind == TY_BOOL;
}

int bitfield_span(const Member *mem) {
    return (mem->bit_offset + mem->bit_width + 7) / 8;
}

long long read_bitfield(const void *aggregate, const Member *mem) {
    uint64_t value;
    __cccc_bitfield_extract(&value, (const unsigned char *)aggregate + mem->offset,
                            mem->bit_offset, mem->bit_width, 1,
                            !bitfield_is_unsigned(mem->ty));
    return (long long)value;
}

void write_bitfield(void *aggregate, const Member *mem, uint64_t value) {
    __cccc_bitfield_insert((unsigned char *)aggregate + mem->offset, &value,
                           mem->bit_offset, mem->bit_width);
}

bool is_flonum(Type *ty) {
    if (!ty)
        return false;
    return ty->kind == TY_FLOAT || ty->kind == TY_DOUBLE ||
           ty->kind == TY_LDOUBLE;
}

// _Decimal32/64/128. Deliberately NOT is_flonum: a decimal value is
// address-based (like a small struct / wide _BitInt), never routed through
// the FReg/fregs[] file, so callers that gate on is_flonum() must not treat
// decimal as flonum, or they'd force a 4/8/16-byte decimal value through a
// flat 64-bit double register -- lossy for d32/d64, impossible for d128.
bool is_struct_or_union(Type *ty) {
    return ty && (ty->kind == TY_STRUCT || ty->kind == TY_UNION);
}

bool atomic_in_register(Type *ty) {
    if (is_flonum(ty) || is_float16(ty) || is_complex(ty) || is_decimal(ty) ||
        ty->is_vector || is_struct_or_union(ty))
        return false;
    return ty->size == 1 || ty->size == 2 || ty->size == 4 || ty->size == 8;
}

bool is_float16(Type *ty) {
    return ty && ty->kind == TY_FLOAT16;
}

bool is_decimal(Type *ty) {
    if (!ty)
        return false;
    return ty->kind == TY_DECIMAL32 || ty->kind == TY_DECIMAL64 ||
           ty->kind == TY_DECIMAL128;
}

// _Decimal32/64/128 and _BitInt(N>128): parsed, type-checked and lowered by
// a native build, -m and --lowered, but never folded and never run by the VM.
bool type_native_only(Type *ty) {
    return ty &&
           (is_decimal(ty) || (ty->kind == TY_BITINT && ty->bit_width > 128));
}

// 0/1/2 for _Decimal32/64/128, or -1 for a non-decimal type.
int dec_width_code(Type *ty) {
    if (!ty)
        return -1;
    switch (ty->kind) {
        case TY_DECIMAL32:
            return 0;
        case TY_DECIMAL64:
            return 1;
        case TY_DECIMAL128:
            return 2;
        default:
            return -1;
    }
}

bool is_complex(Type *ty) {
    if (!ty)
        return false;
    return ty->kind == TY_COMPLEX;
}

bool is_numeric(Type *ty) {
    if (!ty)
        return false;
    return is_integer(ty) || is_flonum(ty) || is_complex(ty) || is_decimal(ty);
}

bool is_error_type(Type *ty) {
    return ty && ty->kind == TY_ERROR;
}

bool is_bool_valued(Type *ty) {
    if (ty && ty->kind == TY_ENUM)
        ty = type_agg(ty)->enum_base_type;
    return ty && ty->kind == TY_BOOL;
}

// The bits that hold an integer type's value.
int integer_width(Type *ty) {
    return is_bool_valued(ty)       ? 1
           : ty->kind == TY_BITINT ? ty->bit_width
                                   : ty->size * CHAR_BIT;
}

bool is_floating(const Type *ty) {
    return is_flonum((Type *)ty) || is_float16((Type *)ty) ||
           is_complex((Type *)ty);
}

// By kind: unqualified() and casts copy the singleton.
bool is_dependent(const Type *ty) {
    return ty && ty->kind == TY_COMPTIME;
}

// an enumerated type is compatible with the implementation-defined
// integer type it was given (C17/C23 6.7.2.2), which is what gcc/clang
// report from __builtin_types_compatible_p and match in a _Generic arm.
// enum_specifier() (parse_types.c) already stamps size/align/is_unsigned
// from that choice, so this reads them back rather than re-deriving. No
// VirtualMachine is in scope here, so only the pre-built singletons may
// be returned -- never a freshly constructed Type.
static Type *enum_compat_type(Type *ty) {
    if (type_agg(ty)->enum_base_type)
        return type_agg(ty)->enum_base_type;
    if (ty->size == 8)
        return ty->is_unsigned ? ty_ulong : ty_long;
    return ty->is_unsigned ? ty_uint : ty_int;
}

// Two spellings of "compatible types". The default (`strict` false, reached
// via is_compatible()) is deliberately qualifier-*insensitive* -- C
// 6.5.16.1/6.5.9p2 let a `char *` and a `const char *` be assigned and
// compared, so the pointer-conversion diagnostics that
// call is_compatible() must not fire on a qualifier mismatch. The strict
// spelling keeps qualifiers, which is the C notion the _Generic arm match
// and __builtin_types_compatible_p want.
//
// Because `_Atomic` is significant at nested positions (`_Atomic int *` and
// `int *` are incompatible under both gcc and clang) but NOT at the top
// level under gcc (`__builtin_types_compatible_p(_Atomic int, int)` is 1
// under gcc, 0 under clang), one comparator is not enough. Four recursion
// helpers, each naming exactly which top-level state it drops:
//
//   helper           drops cvr   drops _Atomic
//   compat_body      yes         yes
//   compat_adjusted  yes         no     (a function's adjusted param/return)
//   compat_q         no          yes
//   compat_nested    no          no     (every position below the top level)
//
// `atomic_strict` is the clang reading of top-level `_Atomic` at the two
// positions where gcc and clang disagree (the is_compatible_qualified entry
// and an array's element type); gcc drops it there. It is threaded through
// every helper so the recursion composes. Only __builtin_types_compatible_p
// sets it; _Generic and redeclarations use the gcc reading.
static bool quals_match(Type *a, Type *b) {
    // cvr only. `_Atomic` significance rides the compat_adjusted /
    // compat_nested split above, never this function -- so _Generic arm
    // selection (which strips the controlling type's own _Atomic first,
    // parse_postfix.c) keeps matching a plain `int:` arm correctly.
    return a->is_const == b->is_const && a->is_volatile == b->is_volatile &&
           a->is_restrict == b->is_restrict;
}

static bool compat_body(Type *t1, Type *t2, bool strict, bool atomic_strict);

static bool compat_q(Type *t1, Type *t2, bool strict, bool atomic_strict) {
    if (strict && !quals_match(t1, t2))
        return false;
    return compat_body(t1, t2, strict, atomic_strict);
}

// drops top-level cvr but keeps _Atomic -- the adjusted-type rule at a
// function's parameter and (gcc) return positions.
static bool compat_adjusted(Type *t1, Type *t2, bool strict,
                            bool atomic_strict) {
    if (strict && t1->is_atomic != t2->is_atomic)
        return false;
    return compat_body(t1, t2, strict, atomic_strict);
}

// keeps cvr AND _Atomic -- every position below the top level.
static bool compat_nested(Type *t1, Type *t2, bool strict, bool atomic_strict) {
    if (strict && t1->is_atomic != t2->is_atomic)
        return false;
    return compat_q(t1, t2, strict, atomic_strict);
}

static bool token_text_equal(const Token *a, const Token *b);

static Token *tag_token(Type *ty) {
    return ty->kind == TY_ENUM ? type_agg(ty)->enum_tag
                               : type_agg(ty)->struct_tag;
}

// Without a tag, the typedef name says which type it is.
static Token *type_name_token(Type *ty) {
    Token *tag = tag_token(ty);
    return tag ? tag : type_agg(ty)->typedef_name;
}

// Each translation unit of a multi-file run has its own Type for a file-scope
// type; one unit has a single Type for such a name.
static bool same_file_scope_name(Type *a, Type *b) {
    return !type_agg(a)->block_scope && !type_agg(b)->block_scope &&
           !tag_token(a) == !tag_token(b) && type_name_token(a) &&
           token_text_equal(type_name_token(a), type_name_token(b));
}

static bool compat_body(Type *t1, Type *t2, bool strict, bool atomic_strict) {
    if (t1 == t2)
        return true;

    // unwrap `origin` into compat_body, never compat_q. copy_type
    // sets origin, and a qualified Type is a copy-with-flag of its
    // unqualified original -- re-running the qualifier check after the
    // unwrap would compare against the stripped original and always fail.
    // Any top-level _Atomic that mattered was already checked by
    // compat_adjusted/compat_nested before control reached here.
    if (t1->origin)
        return compat_body(t1->origin, t2, strict, atomic_strict);

    if (t2->origin)
        return compat_body(t1, t2->origin, strict, atomic_strict);

    // Two enums of one unit are distinct types even at identical
    // width/signedness (verified against gcc-16/clang); only enum-vs-integer
    // maps through the underlying type. No recursion risk since that type can
    // never itself be TY_ENUM (parse_types.c rejects that).
    if (t1->kind == TY_ENUM && t2->kind != TY_ENUM)
        return compat_body(enum_compat_type(t1), t2, strict, atomic_strict);
    if (t2->kind == TY_ENUM && t1->kind != TY_ENUM)
        return compat_body(t1, enum_compat_type(t2), strict, atomic_strict);

    // A variable length array is compatible with an array or another VLA of a
    // compatible element type (C17 6.7.6.2p6).
    if ((t1->kind == TY_VLA && (t2->kind == TY_VLA || t2->kind == TY_ARRAY)) ||
        (t2->kind == TY_VLA && t1->kind == TY_ARRAY))
        return compat_nested(t1->base, t2->base, strict, atomic_strict);

    if (t1->kind != t2->kind)
        return false;

    switch (t1->kind) {
        case TY_CHAR:
            return t1->is_unsigned == t2->is_unsigned &&
                   t1->is_signed_char == t2->is_signed_char;
        case TY_SHORT:
        case TY_INT:
            return t1->is_unsigned == t2->is_unsigned;
        case TY_LONG:
            return t1->is_unsigned == t2->is_unsigned &&
                   t1->is_long_long == t2->is_long_long;
        case TY_BOOL:
        case TY_FLOAT:
        case TY_DOUBLE:
        case TY_LDOUBLE:
        case TY_DECIMAL32:
        case TY_DECIMAL64:
        case TY_DECIMAL128:
        case TY_FLOAT16:
            return true;
        case TY_COMPLEX:
            return compat_nested(t1->base, t2->base, strict, atomic_strict);
        case TY_PTR:
            // the pointee's qualifiers count under `strict` -- this
            // is where `char *` and `const char *` diverge. A pointee
            // `_Atomic` counts too (`_Atomic int *` / `int *` incompatible
            // under both gcc and clang), hence compat_nested.
            return compat_nested(t1->base, t2->base, strict, atomic_strict);
        case TY_BLOCK:
        case TY_FUNC: {
            // A function's return and parameter types are compared after
            // adjustment, which drops their top-level cvr qualifiers (C:
            // `void(const int)` and `void(int)` are compatible). `_Atomic`
            // at those positions is significant. compat_adjusted keeps
            // _Atomic and drops cvr.
            if (!compat_adjusted(t1->return_ty, t2->return_ty, strict,
                                 atomic_strict))
                return false;
            if (t1->is_variadic != t2->is_variadic)
                return false;

            Type *p1 = t1->params;
            Type *p2 = t2->params;
            for (; p1 && p2; p1 = p1->next, p2 = p2->next)
                if (!compat_adjusted(p1, p2, strict, atomic_strict))
                    return false;
            return p1 == NULL && p2 == NULL;
        }
        case TY_ARRAY: {
            // A qualifier on the element type qualifies the array itself,
            // i.e. it is top-level: `char[3]` and `const char[3]` are
            // compatible (verified against gcc-16/clang). `_Atomic` on the
            // element is top-level too -- significant when `atomic_strict`.
            bool elem_ok =
                atomic_strict
                    ? compat_adjusted(t1->base, t2->base, strict, atomic_strict)
                    : compat_body(t1->base, t2->base, strict, atomic_strict);
            if (!elem_ok)
                return false;
            // Compatible when both element types match AND either length is
            // unspecified (`-1`, the array_of() sentinel) or the two lengths
            // are equal -- `int[3]`/`int[3]` and `int[3]`/`int[]` are
            // compatible, `int[3]`/`int[4]` is not (all verified against
            // gcc-16/clang).
            return t1->array_len < 0 || t2->array_len < 0 ||
                   t1->array_len == t2->array_len;
        }
        case TY_BITINT:
            return t1->is_unsigned == t2->is_unsigned &&
                   t1->bit_width == t2->bit_width;
        case TY_NULLPTR_T:
            return true;
        case TY_STRUCT:
        case TY_UNION: {
            // A tag may be complete in one unit and opaque in another.
            Token *tag1 = type_agg(t1)->struct_tag;
            Token *tag2 = type_agg(t2)->struct_tag;
            if (tag1 && tag2 ? !token_text_equal(tag1, tag2)
                             : !same_file_scope_name(t1, t2))
                return false;
            return t1->size < 0 || t2->size < 0 || types_same_layout(t1, t2);
        }
        case TY_ENUM:
            return same_file_scope_name(t1, t2) && types_same_layout(t1, t2);
        default:
            return false;
    }
}

bool is_compatible(Type *t1, Type *t2) {
    // Qualifier-lax; never policy-sensitive.
    return compat_body(t1, t2, false, false);
}

// compatible with pointee (and deeper) qualifiers honored, but
// top-level cvr qualifiers ignored -- the rule __builtin_types_compatible_p
// follows. Top-level `_Atomic` (and array-element `_Atomic`) is significant,
// as in clang. See docs/types.md.
bool is_compatible_qualified(Type *t1, Type *t2) {
    return compat_adjusted(t1, t2, true, true);
}

// As is_compatible_qualified(), but a top-level `_Atomic` is dropped, as in
// gcc: the rule _Generic association collisions and redeclarations follow.
bool is_compatible_ignoring_atomic(Type *t1, Type *t2) {
    return compat_body(t1, t2, true, false);
}

// as is_compatible_qualified but also compares the top-level cvr
// qualifiers, and top-level `_Atomic` (both families agree here -- an
// `_Atomic int:` and a plain `int:` _Generic association are distinct, and a
// controlling expression whose own `_Atomic` was stripped by lvalue
// conversion matches the plain arm). Used for _Generic arm selection /
// collision.
bool is_compatible_qualified_strict(Type *t1, Type *t2) {
    return compat_nested(t1, t2, true, false);
}

static bool token_text_equal(const Token *a, const Token *b) {
    if (!a || !b)
        return a == b;
    return a->len == b->len && !memcmp(a->loc, b->loc, (size_t)a->len);
}

// Layout equality of two types that may come from different parses: a struct
// is never `==` across them, so members are compared by name, offset and type.
// A pointer compares its pointee's name only, so recursive types terminate.
bool types_same_layout(Type *a, Type *b) {
    if (a == b)
        return true;
    if (!a || !b || a->kind != b->kind || a->size != b->size ||
        a->align != b->align || a->is_unsigned != b->is_unsigned)
        return false;
    switch (a->kind) {
        case TY_PTR: {
            Type *pa = a->base, *pb = b->base;
            if (pa && pb && pa->kind == pb->kind &&
                (pa->kind == TY_STRUCT || pa->kind == TY_UNION))
                return token_text_equal(type_name_token(pa),
                                        type_name_token(pb));
            return types_same_layout(pa, pb);
        }
        case TY_ARRAY:
            return a->array_len == b->array_len &&
                   types_same_layout(a->base, b->base);
        case TY_FUNC: {
            if (a->is_variadic != b->is_variadic ||
                !types_same_layout(a->return_ty, b->return_ty))
                return false;
            Type *pa = a->params, *pb = b->params;
            for (; pa && pb; pa = pa->next, pb = pb->next)
                if (!types_same_layout(pa, pb))
                    return false;
            return !pa && !pb;
        }
        case TY_STRUCT:
        case TY_UNION: {
            if (!token_text_equal(type_agg(a)->struct_tag,
                                  type_agg(b)->struct_tag) ||
                a->is_flexible != b->is_flexible ||
                a->is_packed != b->is_packed)
                return false;
            Member *ma = type_agg(a)->members, *mb = type_agg(b)->members;
            for (; ma && mb; ma = ma->next, mb = mb->next) {
                if (!token_text_equal(ma->name, mb->name) ||
                    ma->offset != mb->offset ||
                    ma->is_bitfield != mb->is_bitfield ||
                    ma->bit_offset != mb->bit_offset ||
                    ma->bit_width != mb->bit_width ||
                    !types_same_layout(ma->ty, mb->ty))
                    return false;
            }
            return !ma && !mb;
        }
        case TY_ENUM: {
            EnumConstant *ea = type_agg(a)->enum_constants,
                         *eb = type_agg(b)->enum_constants;
            for (; ea && eb; ea = ea->next, eb = eb->next)
                if (strcmp(ea->name, eb->name) || ea->value != eb->value)
                    return false;
            return !ea && !eb;
        }
        default:
            return true;
    }
}

#define TYPE_EXT_MUT(fn, field, T)                                             \
    T *fn(VirtualMachine *vm, Type *t) {                                       \
        if (!t->field) {                                                       \
            t->field = arena_alloc(&vm->compiler.parser_arena, sizeof(T));     \
            memset(t->field, 0, sizeof(T));                                    \
        }                                                                      \
        return t->field;                                                       \
    }
TYPE_EXT_MUT(type_agg_mut, agg, TypeAgg)
TYPE_EXT_MUT(type_attrs_mut, attrs, TypeAttrs)
TYPE_EXT_MUT(type_arr_mut, arr, TypeArr)
#undef TYPE_EXT_MUT

// Copies *src over *dst, giving dst its own copy of every extension group.
void type_assign(VirtualMachine *vm, Type *dst, const Type *src) {
    *dst = *src;
#define DUP(field, mut)                                                        \
    if (src->field)                                                            \
        *mut(vm, dst) = *src->field;
    dst->agg   = NULL;
    dst->attrs = NULL;
    dst->arr   = NULL;
    DUP(agg, type_agg_mut)
    DUP(attrs, type_attrs_mut)
    DUP(arr, type_arr_mut)
#undef DUP
}

Token *type_tag_token(const Type *ty) {
    switch (ty->kind) {
        case TY_ENUM:
            return type_agg(ty)->enum_tag;
        case TY_STRUCT:
        case TY_UNION:
            return type_agg(ty)->struct_tag;
        default:
            return NULL;
    }
}

Type *copy_type(VirtualMachine *vm, Type *ty) {
    Type *ret = arena_alloc(&vm->compiler.parser_arena, sizeof(Type));
    type_assign(vm, ret, ty);
    ret->origin = ty;
    if ((ret->kind == TY_STRUCT || ret->kind == TY_UNION) && ret->size < 0) {
        Compiler *c = &vm->compiler;
        if (c->incomplete_copies_len == c->incomplete_copies_cap) {
            c->incomplete_copies_cap = c->incomplete_copies_cap * 2 + 8;
            c->incomplete_copies =
                realloc(c->incomplete_copies,
                        c->incomplete_copies_cap * sizeof(Type *));
            if (!c->incomplete_copies)
                error("out of memory");
        }
        c->incomplete_copies[c->incomplete_copies_len++] = ret;
    }
    return ret;
}

// An _Atomic object's layout follows the platform's system compiler. Both raise
// the alignment of a 1, 2, 4, 8 or 16-byte object to its size; clang also pads
// any other object below 16 bytes to the next of those.
static void apply_atomic_layout(Type *ty) {
    if (ty->size < 0 || ty->size > 16 ||
        (ty->kind == TY_ARRAY && !ty->is_vector) || ty->kind == TY_VLA ||
        ty->kind == TY_VOID || ty->kind == TY_FUNC)
        return;
    int size = 1;
    while (size < ty->size)
        size *= 2;
#if defined(__APPLE__)
    ty->size = size;
#endif
    if (ty->size == size && ty->align < size)
        ty->align = size;
}

void set_atomic(Type *ty) {
    ty->is_atomic = true;
    apply_atomic_layout(ty);
}

const Type *atomic_value(const Type *ty) {
    const Type *plain = ty;
    while (plain->is_atomic && plain->origin)
        plain = plain->origin;
    return !plain->is_atomic && plain->kind == ty->kind ? plain : ty;
}

void clear_atomic(Type *ty) {
    const Type *plain = atomic_value(ty);
    ty->is_atomic     = false;
    ty->size          = plain->size;
    ty->align         = plain->align;
}

// Gives the copies made while `ty` was incomplete (`const struct S`) its
// layout. Their qualifiers and attributes stay.
// TODO(#295): linear in the pending copies per completed tag, index them by origin
// if headers with many make it show.
void complete_type_copies(VirtualMachine *vm, Type *ty) {
    Compiler *c    = &vm->compiler;
    int       kept = 0;
    for (int i = 0; i < c->incomplete_copies_len; i++) {
        Type *copy = c->incomplete_copies[i], *from = copy->origin;
        while (from && from != ty)
            from = from->origin;
        if (!from) {
            c->incomplete_copies[kept++] = copy;
            continue;
        }
        copy->size        = ty->size;
        copy->align       = ty->align;
        copy->is_flexible = ty->is_flexible;
        copy->is_packed   = ty->is_packed;
        copy->pack_align  = ty->pack_align;
        if (copy->is_atomic)
            apply_atomic_layout(copy);
        TypeAgg *agg        = type_agg_mut(vm, copy);
        agg->members        = type_agg(ty)->members;
        agg->member_asserts = type_agg(ty)->member_asserts;
    }
    c->incomplete_copies_len = kept;
}

Type *unqualified(VirtualMachine *vm, Type *ty) {
    if (!ty || ty->kind == TY_ERROR ||
        (ty->kind == TY_ARRAY && !ty->is_vector))
        return ty;
    if (ty->is_const || ty->is_volatile || ty->is_restrict || ty->is_atomic) {
        ty              = copy_type(vm, ty);
        ty->is_const    = false;
        ty->is_volatile = false;
        ty->is_restrict = false;
        clear_atomic(ty);
    }
    return ty;
}

Type *pointer_to(VirtualMachine *vm, Type *base) {
    Type *ty        = new_type(vm, TY_PTR, 8, 8);
    ty->base        = base;
    ty->is_unsigned = true;
    return ty;
}

Type *func_type(VirtualMachine *vm, Type *return_ty) {
    // The C spec disallows sizeof(<function type>), but
    // GCC allows that and the expression is evaluated to 1.
    Type *ty      = new_type(vm, TY_FUNC, 1, 1);
    ty->return_ty = return_ty;
    return ty;
}

bool type_is_incomplete(Type *ty) {
    switch (ty->kind) {
        case TY_VOID:
            return true;
        case TY_ARRAY:
            return ty->array_len < 0;
        case TY_STRUCT:
        case TY_UNION:
        case TY_ENUM:
            return ty->size < 0;
        default:
            return false;
    }
}

Type *array_of(VirtualMachine *vm, Type *base, int len) {
    int sz;
    if (len > 0 && __builtin_mul_overflow(base->size, len, &sz))
        error("array size overflow: element size %d times length %d exceeds "
              "INT_MAX",
              base->size, len);
    else
        sz = base->size * len;
    Type *ty      = new_type(vm, TY_ARRAY, sz, base->align);
    ty->base      = base;
    ty->array_len = len;
    return ty;
}

// `_Alignof`/`__alignof__` of a type: its natural alignment, raised by an
// aligned(N) written on the type itself (`typedef int i64 aligned(64)`).
int type_alignof(Type *ty) {
    return ty->decl_align > ty->align ? ty->decl_align : ty->align;
}

// The array an initializer completes `unsized` to, with its attributes.
Type *array_completed(VirtualMachine *vm, Type *unsized, int len) {
    Type *ty = array_of(vm, unsized->base, len);
    if (type_attrs(unsized)->custom_attrs)
        type_attrs_mut(vm, ty)->custom_attrs = type_attrs(unsized)->custom_attrs;
    return ty;
}

// A declaration's attributes describe a declared pointer or array itself.
bool type_takes_object_attrs(const Type *ty) {
    return ty->kind == TY_PTR || ty->kind == TY_ARRAY || ty->kind == TY_VLA;
}

Type *vla_of(VirtualMachine *vm, Type *base, Node *len) {
    Type *ty    = new_type(vm, TY_VLA, 8, 8);
    ty->base    = base;
    type_arr_mut(vm, ty)->vla_len = len;
    return ty;
}

// see the prototype comment (internal.h) and
// Obj.deferred_vla_ptr_init (ast.h). Only chases TY_PTR/TY_ARRAY -- a VLA
// reached through a struct/union member or function return type can't
// appear in a local's own declarator the way `int (*p)[n]` can, so those
// chains are deliberately not walked.
bool type_contains_vla(Type *ty) {
    for (Type *t = ty; t; t = t->base) {
        if (t->kind == TY_VLA)
            return true;
        if (t->kind != TY_PTR && t->kind != TY_ARRAY)
            return false;
    }
    return false;
}

static bool node_has_side_effect(Node *n, int depth) {
    if (!n || depth > 32)
        return false;
    switch (n->kind) {
        case ND_FUNCALL:
        case ND_ASSIGN:
        case ND_STMT_EXPR:
        case ND_CAS:
        case ND_EXCH:
        case ND_ASTORE:
            return true;
        default:
            break;
    }
    return node_has_side_effect(n->lhs, depth + 1) ||
           node_has_side_effect(n->rhs, depth + 1) ||
           node_has_side_effect(node_ctl(n)->cond, depth + 1) ||
           node_has_side_effect(node_ctl(n)->then, depth + 1) ||
           node_has_side_effect(node_ctl(n)->els, depth + 1);
}

// True when `ty` has a `[*]` extent (a VLA row with no length expression).
bool type_has_unspecified_vla(Type *ty) {
    for (Type *t = ty; t; t = t->base)
        if (t->kind == TY_VLA && !type_arr(t)->vla_len)
            return true;
    return false;
}

// True when evaluating a VLA extent in `ty` could be observed (a call, a
// store).
bool type_vla_extent_impure(Type *ty) {
    for (Type *t = ty; t; t = t->base)
        if (t->kind == TY_VLA && node_has_side_effect(type_arr(t)->vla_len, 0))
            return true;
    return false;
}

Type *enum_type(VirtualMachine *vm) {
    return new_type(vm, TY_ENUM, 4, 4); // enums are int-sized (4 bytes)
}

Type *struct_type(VirtualMachine *vm) {
    return new_type(vm, TY_STRUCT, 0, 1);
}

Type *union_type(VirtualMachine *vm) {
    return new_type(vm, TY_UNION, 0, 1);
}

Type *block_type(VirtualMachine *vm, Type *return_ty, Type *params) {
    Type *ty      = new_type(vm, TY_BLOCK, 8, 8); // Block pointers are 8 bytes
    ty->return_ty = return_ty;
    vm->compiler.any_block_type = true;
    ty->params                  = params;
    return ty;
}

Type *complex_type_for(VirtualMachine *vm, Type *base) {
    (void)vm;
    if (!base || base->kind == TY_DOUBLE)
        return ty_dcomplex;
    if (base->kind == TY_FLOAT)
        return ty_fcomplex;
    if (base->kind == TY_LDOUBLE)
        return ty_ldcomplex;
    return ty_dcomplex;
}

// Integer promotion: Convert types smaller than int to int (C99 6.3.1.1)
// char, short, and bit-fields promote to int if all values fit, else unsigned
// int. A bit-field's width is on its member, so see promoted_type().
static Type *integer_promotion(Type *ty) {
    // Don't promote error types or NULL
    if (!ty || ty->kind == TY_ERROR)
        return ty;

    if (!is_integer(ty))
        return ty;

    // C23: _BitInt types are exempt from integer promotion (C23 6.3.1.1p2)
    if (ty->kind == TY_BITINT)
        return ty;

    // Types smaller than int promote to int
    if (ty->size < 4) {
        // If it's unsigned and all values don't fit in int, promote to unsigned
        // int But for char and short, int can hold all values of unsigned
        // char/short Only need unsigned int if original type was already
        // unsigned AND larger than what int can hold In our case, unsigned
        // short max (65535) fits in int, so always promote to int
        return ty_int;
    }

    return ty;
}

// The bit-field whose value `n` is, also through assignments, commas and
// statement expressions, or NULL.
static const Member *bitfield_of(const Node *n) {
    while (n) {
        switch (n->kind) {
            case ND_MEMBER:
                return n->member && n->member->is_bitfield ? n->member : NULL;
            case ND_ASSIGN:
                n = n->lhs;
                break;
            case ND_COMMA:
                n = n->rhs;
                break;
            case ND_CAST: // s.f++: ((p = &s, p->f = ...), old)
                if (!n->is_inc_dec_result || n->lhs->kind != ND_COMMA)
                    return NULL;
                n = n->lhs->lhs;
                break;
            case ND_STMT_EXPR:
                n = n->body;
                while (n && n->next)
                    n = n->next;
                if (!n || n->kind != ND_EXPR_STMT)
                    return NULL;
                n = n->lhs;
                break;
            default:
                return NULL;
        }
    }
    return NULL;
}

// A bit-field wider than int. gcc types it by its width, clang by its declared
// type, which cccc follows; a cast to that type keeps a gcc host compiler to it.
static bool node_is_wide_bitfield(const Node *n) {
    if (!n->ty || !is_integer(n->ty) || n->ty->kind == TY_BITINT)
        return false;
    const Member *field = bitfield_of(n);
    return field && field->bit_width > 32;
}

// The type an arithmetic operand promotes to. A bit-field narrower than 32 bits
// promotes to int whatever its declared type, and a 32-bit one to int or
// unsigned int. Wider ones keep their declared type (gcc alone types them by
// width).
static Type *promoted_type(const Node *n) {
    Type *ty = n->ty;
    if (ty && is_integer(ty) && ty->kind != TY_BITINT) {
        const Member *field = bitfield_of(n);
        if (field && field->bit_width < 32)
            return ty_int;
        if (field && field->bit_width == 32)
            return bitfield_is_unsigned(ty) ? ty_uint : ty_int;
    }
    return integer_promotion(ty);
}

// Whether arithmetic treats `n` as it would treat a `ty`.
bool promotes_like(const Node *n, Type *ty) {
    Type *a = promoted_type(n), *b = integer_promotion(ty);
    return a->kind == b->kind && a->is_unsigned == b->is_unsigned &&
           !node_is_wide_bitfield(n);
}

static Type *enum_promoted(VirtualMachine *vm, Type *ty);

// Integer promotion of a unary +, ~ or shift operand. Qualifiers and a
// typedef's aligned(N) are dropped too: the promoted result is plain `int`.
Node *promote_operand(VirtualMachine *vm, Node *n) {
    add_type(vm, n);
    if (!is_integer(n->ty))
        return n;
    Type *promoted = unqualified(vm, enum_promoted(vm, promoted_type(n)));
    return promoted == n->ty && !node_is_wide_bitfield(n)
               ? n
               : new_cast(vm, n, promoted);
}

Type *default_promoted(Type *p) {
    return p->kind == TY_FLOAT ? ty_double : integer_promotion(p);
}

// A K&R definition receives its arguments as the caller passes them: after the
// default promotions, or as an earlier prototype declared them. Returns that
// type when it differs from the declared parameter type, else NULL.
Type *knr_param_passed_type(Obj *fn, Type *def_ty, Obj *param,
                            Type *call_param) {
    if (!def_ty || !def_ty->is_knr_def)
        return NULL;
    Type *passed = default_promoted(param->ty);
    if (fn->ty != def_ty && !fn->ty->is_knr_def && call_param)
        passed = call_param;
    return is_compatible(passed, param->ty) ? NULL : passed;
}

// An identifier-list definition (`int f(a) char a; {}`) is compatible with a
// prototype whose parameters are its parameters' promoted types; against `()`
// only the return type matters. A definition following the prototype is also
// accepted with its parameters as written, as gcc does.
static bool knr_params_compatible(Type *old_ty, Type *new_ty) {
    if (old_ty->is_unprototyped || new_ty->is_unprototyped)
        return true;
    if (old_ty->is_variadic != new_ty->is_variadic)
        return false;
    Type *po = old_ty->params;
    Type *pn = new_ty->params;
    for (; po && pn; po = po->next, pn = pn->next) {
        Type *to = old_ty->is_knr_def ? default_promoted(po) : po;
        Type *tn = new_ty->is_knr_def ? default_promoted(pn) : pn;
        bool  ok = is_compatible(to, tn);
        if (!ok && new_ty->is_knr_def && !old_ty->is_knr_def)
            ok = is_compatible(po, pn);
        if (!ok)
            return false;
    }
    return !po && !pn;
}

// The 1-based position of the first parameter an identifier-list definition
// matches a prototype by its written type only, not its promoted type; else 0.
int knr_unpromoted_param(Type *proto, Type *def) {
    if (!def->is_knr_def || proto->is_knr_def || proto->is_unprototyped)
        return 0;
    int   i  = 1;
    Type *pd = def->params;
    for (Type *pp = proto->params; pp && pd; pp = pp->next, pd = pd->next, i++)
        if (!is_compatible(pp, default_promoted(pd)))
            return i;
    return 0;
}

// A parameter an unprototyped declaration can be paired with: its type must
// survive the default argument promotions unchanged (C17 6.7.6.3p15).
static bool survives_default_promotion(Type *p) {
    return default_promoted(p) == p;
}

// Whether a function redeclaration agrees with the earlier declaration
// (C17 6.2.7, 6.7.6.3p15). `()` before C23 is compatible with any
// non-variadic prototype whose parameters are unchanged by the default
// argument promotions; an unprototyped definition takes no parameters.
bool is_compatible_fn_redecl(Type *old_ty, bool old_def, Type *new_ty,
                             bool new_def) {
    if (!is_compatible_ignoring_atomic(old_ty->return_ty, new_ty->return_ty))
        return false;
    if (old_ty->is_unprototyped && new_ty->is_unprototyped)
        return true;
    if (old_ty->is_knr_def || new_ty->is_knr_def)
        return knr_params_compatible(old_ty, new_ty);
    if (!old_ty->is_unprototyped && !new_ty->is_unprototyped) {
        // Not is_compatible_qualified(old_ty, new_ty): a function type copied
        // to apply an attribute compares against its pre-attribute origin.
        if (old_ty->is_variadic != new_ty->is_variadic)
            return false;
        Type *po = old_ty->params;
        Type *pn = new_ty->params;
        for (; po && pn; po = po->next, pn = pn->next)
            if (!is_compatible_ignoring_atomic(po, pn))
                return false;
        return !po && !pn;
    }

    Type *proto       = old_ty->is_unprototyped ? new_ty : old_ty;
    bool  unproto_def = old_ty->is_unprototyped ? old_def : new_def;
    if (proto->is_variadic)
        return false;
    if (unproto_def && proto->params)
        return false;
    for (Type *p = proto->params; p; p = p->next)
        if (!survives_default_promotion(p))
            return false;
    return true;
}

// Whether `n` names storage whose address can be taken. A member chain is
// judged by its root; an error-typed node passes so one error does not cascade.
bool node_is_lvalue(Node *n, int flags) {
    if (n->ty && is_error_type(n->ty))
        return true;
    Node *root = n;
    while (root->kind == ND_MEMBER && root->lhs) {
        if ((flags & LV_NO_BITFIELD) && root->member &&
            root->member->is_bitfield)
            return false;
        root = root->lhs;
    }
    if ((flags & LV_NO_ARRAY) && n->ty && n->ty->kind == TY_ARRAY)
        return false;
    switch (root->kind) {
        case ND_VAR:
        case ND_DEREF:
        case ND_VLA_PTR:
            return true;
        case ND_COMMA:
            return (flags & LV_TEMP_COMMA) && !root->is_user_comma &&
                   !root->is_operator_seq;
        default:
            return false;
    }
}

const char *cc_lvalue_problem(NodeKind kind, Node *operand) {
    bool is_addr = kind == ND_ADDR;
    // The address goes to the last operand, where C has none for `(a, b)`.
    while (is_addr && operand->kind == ND_COMMA)
        operand = operand->rhs;
    if (!node_is_lvalue(operand, LV_TEMP_COMMA))
        return is_addr ? "cannot take the address of an rvalue"
                       : "expression is not assignable";
    if (is_addr && !node_is_lvalue(operand, LV_TEMP_COMMA | LV_NO_BITFIELD))
        return "cannot take address of bitfield";
    return NULL;
}

void reject_rvalue(VirtualMachine *vm, Node *n, const char *msg) {
    if (!node_is_lvalue(n, LV_TEMP_COMMA))
        error_tok(vm, n->tok, "%s", msg);
}

// Whether the lvalue `n` lies in a string literal, as `"a"[0]` does.
static bool is_in_string_literal(Node *n) {
    int depth = 0; // dereferences less address-of operators
    for (;; n = n->kind == ND_COMMA ? n->rhs : n->lhs) {
        switch (n->kind) {
            case ND_DEREF:
                depth++;
                break;
            case ND_ADDR:
                depth--;
                break;
            case ND_ADD:
            case ND_SUB:
            case ND_CAST:
            case ND_COMMA:
                break;
            case ND_VAR:
                return depth == 1 && n->var->is_string_literal;
            default:
                return false;
        }
    }
}

void check_assignable(VirtualMachine *vm, Node *n) {
    reject_rvalue(vm, n, "expression is not assignable");
    if (is_in_string_literal(n))
        error_tok(vm, n->tok, "cannot write to a string literal");
}

// Integer conversion rank (C23 6.3.1.1): by width, then a _BitInt below the
// standard types and long long above long.
static int get_integer_rank(Type *ty) {
    enum { BY_WIDTH = 4, STANDARD = 1, LONG_LONG = 2 };
    switch (ty->kind) {
        case TY_LONG:
            return 64 * BY_WIDTH + (ty->is_long_long ? LONG_LONG : STANDARD);
        case TY_INT:
            return 32 * BY_WIDTH + STANDARD;
        case TY_SHORT:
            return 16 * BY_WIDTH + STANDARD;
        case TY_CHAR:
            return 8 * BY_WIDTH + STANDARD;
        case TY_BOOL:
            return 1;
        case TY_ENUM:
            if (type_agg(ty)->enum_base_type)
                return get_integer_rank(type_agg(ty)->enum_base_type);
            return ty->size * CHAR_BIT * BY_WIDTH + STANDARD;
        case TY_BITINT:
            return ty->bit_width * BY_WIDTH;
        default:
            return -1;
    }
}

// A typedef's aligned(N) rides on its Type (Type.decl_align). The common type
// keeps it only when an operand's own type is the common type; two operands of
// the same type with different requests yield the plain type, as in gcc/clang.
// A fresh copy, so the operand's qualifiers don't leak into the result.
// A copy of `ty` with its natural alignment, for a result that drops a
// typedef's aligned(N).
static Type *without_typedef_align(VirtualMachine *vm, Type *ty) {
    Type *natural = ty;
    while (natural->align_set && natural->origin)
        natural = natural->origin;
    Type *copy       = copy_type(vm, ty);
    copy->align      = natural->align;
    copy->align_set  = false;
    copy->decl_align = 0;
    return copy;
}

// An enum promotes to its integer type, which has no typedef's aligned(N).
static Type *enum_promoted(VirtualMachine *vm, Type *ty) {
    return ty->kind == TY_ENUM && ty->align_set ? without_typedef_align(vm, ty)
                                                : ty;
}

static Type *common_keeping_align(VirtualMachine *vm, Type *plain, Type *a,
                                  Type *b) {
    bool  ma = a->kind == plain->kind, mb = b->kind == plain->kind;
    Type *src = NULL;
    if (ma && mb)
        src = a->decl_align == b->decl_align ? a : NULL;
    else if (ma)
        src = a;
    else if (mb)
        src = b;
    if (!src || !src->decl_align)
        return plain;
    Type *ty       = copy_type(vm, plain);
    ty->decl_align = src->decl_align;
    if (src->align_set) {
        ty->align     = src->align;
        ty->align_set = true;
    }
    return ty;
}

int cc_int_width(const Type *ty) {
    return ty->kind == TY_BITINT ? ty->bit_width : ty->size * 8;
}

// clang multiplies in the narrowest type that holds both operands and the
// result, and over 64 bits calls __muloti4, which Linux's libgcc lacks.
static bool overflow_mul_is_wide(Type *a, Type *b, Type *to) {
    Type *types[]    = {a, b, to};
    bool  any_signed = !a->is_unsigned || !b->is_unsigned || !to->is_unsigned;
    for (int i = 0; i < 3; i++)
        if (types[i]->size > 8 ||
            (types[i]->size == 8 && types[i]->is_unsigned && any_signed))
            return true;
    return false;
}

bool cc_overflow_is_call(Node *node) {
    Type *to = node_atom(node)->cas_addr->ty->base;
    return cc_int_width(to) != to->size * 8 ||
           (node->val == 2 &&
            overflow_mul_is_wide(node->lhs->ty, node->rhs->ty, to));
}

static Type *arith_common_type(VirtualMachine *vm, Type *ty1, Type *ty2);

// Usual arithmetic conversions (C99 6.3.1.8). The result is an rvalue type, so
// it carries no qualifiers.
static Type *get_common_type(VirtualMachine *vm, Type *ty1, Type *ty2) {
    return unqualified(vm, arith_common_type(vm, ty1, ty2));
}

static Type *arith_common_type(VirtualMachine *vm, Type *ty1, Type *ty2) {
    // Handle error types - propagate error
    if (!ty1 || !ty2 || ty1->kind == TY_ERROR || ty2->kind == TY_ERROR)
        return ty_error;
    if (is_dependent(ty1) || is_dependent(ty2))
        return ty_comptime;

    if (is_complex(ty1) || is_complex(ty2)) {
        Type *base1 = is_complex(ty1) ? ty1->base : ty1;
        Type *base2 = is_complex(ty2) ? ty2->base : ty2;
        return complex_type_for(vm, get_common_type(vm, base1, base2));
    }

    // C23 nullptr_t vs. pointer (or function, which decays to a pointer):
    // the result is the pointer type, e.g. `ptr == nullptr`.
    if (ty1->kind == TY_NULLPTR_T && (ty2->base || ty2->kind == TY_FUNC))
        return ty2->base ? pointer_to(vm, ty2->base) : pointer_to(vm, ty2);
    if (ty2->kind == TY_NULLPTR_T && (ty1->base || ty1->kind == TY_FUNC))
        return ty1->base ? pointer_to(vm, ty1->base) : pointer_to(vm, ty1);

    // Handle pointer arithmetic
    if (ty1->base)
        return pointer_to(vm, ty1->base);

    // Handle function pointers
    if (ty1->kind == TY_FUNC)
        return pointer_to(vm, ty1);
    if (ty2->kind == TY_FUNC)
        return pointer_to(vm, ty2);

    // C23 decimal floating types: per the standard, mixing a decimal
    // type with a standard (binary) floating type in an operation is a
    // constraint violation, not an implicit conversion -- unlike int<->float,
    // there's no common representation to convert through. Decimal<->decimal
    // ranks _Decimal128 > _Decimal64 > _Decimal32 (by size, like the binary
    // float steps below); decimal<->integer converts the integer operand to
    // the decimal type. An explicit cast (DF2D3/DD2F3-backed) is always
    // legal regardless of this rule -- it just isn't reached via
    // usual_arith_conv/get_common_type.
    if (is_decimal(ty1) || is_decimal(ty2)) {
        if (is_flonum(ty1) || is_flonum(ty2))
            return ty_error; // caller (usual_arith_conv) reports the diagnostic
        if (is_decimal(ty1) && is_decimal(ty2))
            return ty1->size >= ty2->size ? ty1 : ty2;
        return is_decimal(ty1) ? ty1 : ty2;
    }

    // Step 1: If either operand has type long double, the other is converted to
    // long double
    if (ty1->kind == TY_LDOUBLE || ty2->kind == TY_LDOUBLE)
        return common_keeping_align(vm, ty_ldouble, ty1, ty2);

    // Step 2: Otherwise, if either operand has type double, the other is
    // converted to double
    if (ty1->kind == TY_DOUBLE || ty2->kind == TY_DOUBLE)
        return common_keeping_align(vm, ty_double, ty1, ty2);

    // Step 3: Otherwise, if either operand has type float, the other is
    // converted to float
    if (ty1->kind == TY_FLOAT || ty2->kind == TY_FLOAT)
        return common_keeping_align(vm, ty_float, ty1, ty2);

    if (ty1->kind == TY_FLOAT16 || ty2->kind == TY_FLOAT16)
        return common_keeping_align(vm, ty_float16, ty1, ty2);

    // Step 4: Otherwise, integer promotions are performed on both operands
    ty1 = enum_promoted(vm, integer_promotion(ty1));
    ty2 = enum_promoted(vm, integer_promotion(ty2));

    // Step 5: If both operands have the same type, no further conversion is
    // needed. For _BitInt, also require matching bit_width (different widths go
    // to step 6).
    if (ty1->kind == ty2->kind && ty1->is_unsigned == ty2->is_unsigned &&
        ty1->is_long_long == ty2->is_long_long &&
        (ty1->kind != TY_BITINT || ty1->bit_width == ty2->bit_width)) {
        if (ty1->decl_align == ty2->decl_align)
            return ty1;
        // Two aligned(N) variants of one type: the result drops both.
        return without_typedef_align(vm, ty1);
    }

    // Step 6: If both operands have signed integer types or both have unsigned
    // integer types, the operand with lesser integer conversion rank is
    // converted to the type of the operand with greater rank
    if (ty1->is_unsigned == ty2->is_unsigned) {
        return (get_integer_rank(ty1) >= get_integer_rank(ty2)) ? ty1 : ty2;
    }

    // Step 7: Otherwise, if the type of the operand with unsigned integer type
    // has rank greater than or equal to the rank of the type of the other
    // operand, the operand with signed integer type is converted to the type of
    // the operand with unsigned integer type
    Type *unsigned_ty = ty1->is_unsigned ? ty1 : ty2;
    Type *signed_ty   = ty1->is_unsigned ? ty2 : ty1;

    if (get_integer_rank(unsigned_ty) >= get_integer_rank(signed_ty))
        return unsigned_ty;

    // Step 8: Otherwise, if the type of the operand with signed integer type
    // can represent all values of the type of the operand with unsigned integer
    // type, the operand with unsigned integer type is converted to the type of
    // the operand with signed integer type
    if (cc_int_width(signed_ty) > cc_int_width(unsigned_ty))
        return signed_ty;

    // Step 9: Otherwise, both operands are converted to the unsigned integer
    // type corresponding to the type of the operand with signed integer type
    // A copy's `origin` is the signed type, which compatibility unwraps to.
    if (signed_ty->kind == TY_LONG)
        return signed_ty->is_long_long ? ty_ullong : ty_ulong;
    if (signed_ty->kind == TY_INT)
        return ty_uint;
    Type *result        = without_typedef_align(vm, signed_ty);
    result->is_unsigned = true;
    return result;
}

// For many binary operators, we implicitly promote operands so that
// both operands have the same type. Any integral type smaller than
// int is always promoted to int. If the type of one operand is larger
// than the other's (e.g. "long" vs. "int"), the smaller operand will
// be promoted to match with the other.
//
// This operation is called the "usual arithmetic conversion".
static void usual_arith_conv(VirtualMachine *vm, Node **lhs, Node **rhs) {
    // decimal<->binary-float mixing is a real diagnostic, not silent
    // error-type propagation -- checked here (not left to get_common_type's
    // ty_error return) because that return value is shared with genuine
    // upstream-error propagation and must not be conflated with it.
    if ((is_decimal((*lhs)->ty) && is_flonum((*rhs)->ty)) ||
        (is_flonum((*lhs)->ty) && is_decimal((*rhs)->ty))) {
        error_tok(vm, (*lhs)->tok,
                  "operands of type '_Decimal' and a standard floating type "
                  "may not be mixed implicitly; use an explicit cast");
        return;
    }
    Type *lty = (*lhs)->ty, *rty = (*rhs)->ty;
    if (is_integer(lty) && is_integer(rty)) {
        lty = promoted_type(*lhs);
        rty = promoted_type(*rhs);
    }
    Type *ty = get_common_type(vm, lty, rty);
    // Skip casting if we have error types - they propagate automatically
    if (ty->kind == TY_ERROR || is_dependent(ty))
        return;
    *lhs = new_cast(vm, *lhs, ty);
    *rhs = new_cast(vm, *rhs, ty);
}

// Whether `ty` is reflection.h's `__cccc_<name>` struct, which user types
// cannot collide with.
bool is_reflect_struct(const Type *ty, const char *name) {
    if (!ty || ty->kind != TY_STRUCT)
        return false;
    const Token *tag = type_agg(ty)->struct_tag ? type_agg(ty)->struct_tag
                                                : type_agg(ty)->typedef_name;
    return tag && tag->len == (int)strlen(name) + 7 &&
           strncmp(tag->loc, "__cccc_", 7) == 0 &&
           strncmp(tag->loc + 7, name, strlen(name)) == 0;
}

// The name of the reflection handle `ty` points to, or NULL.
static const char *handle_of(const Type *ty) {
    static const char *const names[] = {
        "Token",  "Node",      "Type",       "Obj",    "Member",
        "Reader", "TokCursor", "AttrTarget", "EnumConstant", "TokenSeq",
    };
    if (ty->kind != TY_PTR)
        return NULL;
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if (is_reflect_struct(ty->base, names[i]))
            return names[i];
    return NULL;
}

static const char *article(const char *name) {
    return strchr("AEO", name[0]) ? "an" : "a";
}

// Comptime code runs with warnings off, so a mixed up handle would pass silently
// and only fail inside a builtin. void * and a null constant stay allowed.
static void reject_wrong_handle(VirtualMachine *vm, Node *expr, Type *to,
                                Token *tok) {
    Type  *from = expr->ty;
    Token *at   = expr->tok ? expr->tok : tok;
    if (!vm->compiler.comptime.in_macro_mode || is_dependent(from))
        return;
    const char *src = handle_of(from);
    const char *dst = handle_of(to);
    if (src && dst) {
        if (src == dst)
            return;
        bool quote = !strcmp(src, "Token") && !strcmp(dst, "Node");
        error_tok(vm, at, "%s %s * is not %s %s *%s", article(src), src,
                  article(dst), dst, quote ? "; build one with Quote()" : "");
    }
    if (dst) {
        if (from->kind == TY_PTR && from->base->kind == TY_VOID)
            return;
        if (is_integer(from) && expr->kind == ND_NUM && expr->val == 0)
            return;
        if (from->kind == TY_PTR || from->kind == TY_ARRAY ||
            from->kind == TY_FUNC || is_numeric(from))
            error_tok(vm, at, "this value is not %s %s *", article(dst), dst);
    }
    if (src) {
        if (to->kind == TY_BOOL ||
            (to->kind == TY_PTR && to->base->kind == TY_VOID))
            return;
        if (to->kind == TY_PTR || is_numeric(to))
            error_tok(vm, at, "cannot convert %s %s * to '%s'",
                      article(src), src, cc_type_spelling(vm, to));
    }
}

// is_compatible() does not know that `()` matches a prototype.
static bool pointees_compatible(Type *a, Type *b) {
    if (a->kind == TY_BLOCK && b->kind == TY_BLOCK &&
        (a->is_unprototyped || b->is_unprototyped))
        return is_compatible_qualified(a->return_ty, b->return_ty);
    if (a->kind == TY_FUNC && b->kind == TY_FUNC &&
        (a->is_unprototyped || b->is_unprototyped || a->is_knr_def ||
         b->is_knr_def))
        return is_compatible_fn_redecl(a, false, b, false);
    return is_compatible_qualified(a, b);
}

// An inferred return type may be an enum where the block type says `int`.
static bool blocks_compatible(Type *a, Type *b) {
    Type *x = a->return_ty, *y = b->return_ty;
    if ((x->kind == TY_ENUM) == (y->kind == TY_ENUM) || !is_integer(x) ||
        !is_integer(y) || x->size != y->size)
        return pointees_compatible(a, b);
    Type same      = *a;
    same.origin    = NULL;
    same.return_ty = y;
    return pointees_compatible(&same, b);
}

// gcc and clang reject other pointer mismatches but only warn about this one.
static bool differs_in_sign_only(Type *a, Type *b) {
    return a->kind != TY_ENUM && a->kind != TY_BOOL && is_integer(a) &&
           a->kind == b->kind && a->size == b->size &&
           (a->is_unsigned != b->is_unsigned ||
            a->is_signed_char != b->is_signed_char) &&
           a->is_long_long == b->is_long_long;
}

// C23 6.3.2.3p3: an integer constant expression equal to 0, or one cast to an
// unqualified `void *`. (An address constant such as an offsetof chain is not.)
bool is_null_ptr_const(VirtualMachine *vm, Node *n) {
    Type *ty = n->ty;
    if (ty && ty->kind == TY_PTR && ty->base && ty->base->kind == TY_VOID &&
        !ty->base->is_const && !ty->base->is_volatile &&
        !ty->base->is_restrict && !ty->base->is_atomic) {
        while (n->kind == ND_CAST && n->lhs && n->lhs->ty &&
               n->lhs->ty->kind == TY_PTR)
            n = n->lhs;
        if (n->kind == ND_CAST && n->lhs)
            n = n->lhs;
        ty = n->ty;
    }
    return ty && is_integer(ty) && is_const_expr(vm, n) && eval(vm, n) == 0;
}

static bool fn_is_prototyped(Type *t) {
    return !t->is_unprototyped && !t->is_knr_def;
}

// C23 6.2.7p3: the composite of two compatible types. `a` itself comes back
// when nothing differs, so the common case allocates nothing.
static Type *composite_type(VirtualMachine *vm, Type *a, Type *b) {
    if (a == b || !a || !b)
        return a;
    bool arrays = (a->kind == TY_ARRAY || a->kind == TY_VLA) &&
                  (b->kind == TY_ARRAY || b->kind == TY_VLA);
    if (a->kind != b->kind && !arrays)
        return a;
    switch (a->kind) {
        case TY_ARRAY:
        case TY_VLA: {
            // A sized array beats a VLA, which beats an unknown size.
            Type *win = a;
            if (b->kind == TY_ARRAY && b->array_len >= 0 &&
                !(a->kind == TY_ARRAY && a->array_len >= 0))
                win = b;
            else if (b->kind == TY_VLA && a->kind == TY_ARRAY && a->array_len < 0)
                win = b;
            Type *elem = composite_type(vm, win->base,
                                        win == a ? b->base : a->base);
            if (elem == win->base)
                return win;
            Type *ty = win->kind == TY_VLA
                           ? vla_of(vm, elem, type_arr(win)->vla_len)
                           : array_of(vm, elem, win->array_len);
            ty->is_const    = win->is_const;
            ty->is_volatile = win->is_volatile;
            return ty;
        }
        case TY_PTR: {
            Type *base = composite_type(vm, a->base, b->base);
            if (base == a->base)
                return a;
            Type *ty        = copy_type(vm, a);
            ty->base        = base;
            return ty;
        }
        case TY_FUNC: {
            if (fn_is_prototyped(a) != fn_is_prototyped(b)) {
                Type *proto = fn_is_prototyped(a) ? a : b;
                return proto;
            }
            if (!fn_is_prototyped(a))
                return a;
            Type *ret     = composite_type(vm, a->return_ty, b->return_ty);
            bool  changed = ret != a->return_ty;
            Type  head    = {};
            Type *cur     = &head;
            Type *pa      = a->params, *pb = b->params;
            for (; pa && pb; pa = pa->next, pb = pb->next) {
                Type *pc = composite_type(vm, pa, pb);
                if (pc != pa) {
                    changed = true;
                    pc      = copy_type(vm, pc);
                    pc->param_name     = pa->param_name;
                    pc->param_name_pos = pa->param_name_pos;
                } else {
                    pc = copy_type(vm, pa);
                }
                cur = cur->next = pc;
                cur->next       = NULL;
            }
            if (!changed)
                return a;
            Type *ty      = copy_type(vm, a);
            ty->return_ty = ret;
            ty->params    = head.next;
            return ty;
        }
        default:
            return a;
    }
}

// The `?:` result pointee for two pointer arms (C23 6.5.15p7), with both
// arms' qualifiers. Incompatible pointees give `void`, diagnosed like
// assignment.
static Type *cond_pointee(VirtualMachine *vm, Token *tok, Type *tb, Type *eb) {
    Type *base;
    if (tb->kind == TY_VOID || eb->kind == TY_VOID) {
        base = ty_void;
    } else if (pointees_compatible(unqualified(vm, tb),
                                   unqualified(vm, eb))) {
        base = composite_type(vm, unqualified(vm, tb), unqualified(vm, eb));
    } else {
        if (differs_in_sign_only(tb, eb))
            warn_tok(vm, tok, CCCC_WARN_POINTER_SIGN,
                     "pointer targets in conditional expression differ in "
                     "signedness");
        else
            warn_tok(vm, tok, CCCC_WARN_INCOMPATIBLE_POINTER_TYPES,
                     "pointer type mismatch in conditional expression");
        base = ty_void;
    }
    bool c = tb->is_const || eb->is_const;
    bool v = tb->is_volatile || eb->is_volatile;
    bool r = tb->is_restrict || eb->is_restrict;
    if (!c && !v && !r)
        return unqualified(vm, base);
    base              = copy_type(vm, unqualified(vm, base));
    base->is_const    = c;
    base->is_volatile = v;
    base->is_restrict = r;
    return base;
}

// `==`, `!=`, `<` and the like on two pointers to unrelated types (C23
// 6.5.9p2, 6.5.9p6 and 6.5.8p2).
static void warn_distinct_pointer_compare(VirtualMachine *vm, Node *node) {
    if (vm->compiler.in_type_lookahead)
        return;
    Type *l = node->lhs->ty;
    Type *r = node->rhs->ty;
    if (!l || !r)
        return;
    if (l->kind == TY_ARRAY)
        l = pointer_to(vm, l->base);
    if (r->kind == TY_ARRAY)
        r = pointer_to(vm, r->base);
    if (l->kind != TY_PTR || r->kind != TY_PTR || !l->base || !r->base ||
        l->base->kind == TY_VOID || r->base->kind == TY_VOID ||
        pointees_compatible(l->base, r->base) ||
        differs_in_sign_only(l->base, r->base))
        return;
    warn_tok(vm, node->tok, CCCC_WARN_COMPARE_DISTINCT_POINTER_TYPES,
             "comparison of distinct pointer types");
}

// Emit a -Wconversion / -Wsign-conversion / -Wfloat-conversion warning if the
// implicit conversion from expr->ty to `to` is lossy.  Call this BEFORE
// new_cast() so expr->ty is still the source type.
//
// Categories:
//   -Wconversion      integer -> narrower integer (by size)
//   -Wsign-conversion integer -> same-or-narrower integer with differing
//   signedness -Wfloat-conversion float -> integer, integer -> float, or float
//   -> narrower float
//
// Integer cases are suppressed when the source is a constant that fits in the
// destination type (e.g. `char c = 0;` is silent).
void warn_implicit_conversion(VirtualMachine *vm, Node *expr, Type *to,
                              Token *tok) {
    if (!vm || !expr || !to || !expr->ty)
        return;
    Type *from = expr->ty;
    // Skip error types and identical types.
    if (from->kind == TY_ERROR || to->kind == TY_ERROR || is_dependent(from) ||
        is_dependent(to))
        return;

    reject_wrong_handle(vm, expr, to, tok);
    if (from->is_vector && to->kind == TY_PTR &&
        !vm->compiler.in_type_lookahead)
        error_tok(vm, tok, "a vector does not convert to a pointer");

    // An array or function operand converts to a pointer first.
    if ((to->kind == TY_PTR || (is_integer(to) && to->kind != TY_BOOL)) &&
        (from->kind == TY_ARRAY || from->kind == TY_VLA) && from->base) {
        from = pointer_to(vm, expr->ty->base);
    }
    else if ((to->kind == TY_PTR || to->kind == TY_BLOCK) &&
             from->kind == TY_FUNC)
        from = pointer_to(vm, from);

    // A block converts to a compatible block type and to and from `void *`.
    bool from_addr = from->kind == TY_PTR || from->kind == TY_BLOCK;
    bool to_addr   = to->kind == TY_PTR || to->kind == TY_BLOCK;
    if (from_addr && to_addr &&
        (from->kind == TY_BLOCK || to->kind == TY_BLOCK)) {
        Type *other = from->kind == TY_BLOCK ? to : from;
        if (other->kind == TY_PTR ? other->base->kind != TY_VOID
                                  : !blocks_compatible(from, to))
            warn_tok(vm, tok, CCCC_WARN_INCOMPATIBLE_POINTER_TYPES,
                     "incompatible block types");
        return;
    }

    // Check for discarded qualifiers in pointer assignments (e.g. const char*
    // -> char*). This must come before the early return for same-kind types
    // below.
    if (from->kind == TY_PTR && to->kind == TY_PTR) {
        Type *from_base = from->base;
        Type *to_base   = to->base;
        // An array's element qualifiers are its own.
        Type *from_elem = from_base;
        Type *to_elem   = to_base;
        while (from_elem && from_elem->kind == TY_ARRAY)
            from_elem = from_elem->base;
        while (to_elem && to_elem->kind == TY_ARRAY)
            to_elem = to_elem->base;
        if (from_elem && to_elem) {
            char buf[128];
            buf[0] = '\0';
            if (from_elem->is_const && !to_elem->is_const)
                strcat(buf, "'const'");
            if (from_elem->is_volatile && !to_elem->is_volatile) {
                if (buf[0])
                    strcat(buf, ", ");
                strcat(buf, "'volatile'");
            }
            if (from_elem->is_restrict && !to_elem->is_restrict) {
                if (buf[0])
                    strcat(buf, ", ");
                strcat(buf, "'restrict'");
            }
            if (buf[0]) {
                int count = (from_elem->is_const && !to_elem->is_const) +
                            (from_elem->is_volatile && !to_elem->is_volatile) +
                            (from_elem->is_restrict && !to_elem->is_restrict);
                warn_tok(vm, tok, CCCC_WARN_DISCARDED_QUALIFIERS,
                         "assignment discards %s qualifier%s from pointer "
                         "target type",
                         buf, count > 1 ? "s" : "");
            }
        }
        // -Wincompatible-pointer-types: non-void pointee type mismatch
        if (from_base && to_base && from_base->kind != TY_VOID &&
            to_base->kind != TY_VOID &&
            !pointees_compatible(from_base, to_base)) {
            if (differs_in_sign_only(from_base, to_base))
                warn_tok(vm, tok, CCCC_WARN_POINTER_SIGN,
                         "pointer targets differ in signedness");
            else
                warn_tok(vm, tok, CCCC_WARN_INCOMPATIBLE_POINTER_TYPES,
                         "incompatible pointer types");
        }
        return;
    }

    // -Wint-conversion: implicit integer <-> pointer conversion with no cast
    // (e.g. `const char *p = 'a';` or `int n = some_ptr;`). A null pointer
    // constant and a conversion to bool are not among them.
    if ((vm->compiler.warnings & CCCC_WARN_INT_CONVERSION) &&
        ((to_addr && is_integer(from)) ||
         (from_addr && is_integer(to) && to->kind != TY_BOOL))) {
        if (!(to_addr && is_null_ptr_const(vm, expr)))
            warn_tok(vm, tok, CCCC_WARN_INT_CONVERSION,
                     to_addr
                         ? "incompatible integer to pointer conversion"
                         : "incompatible pointer to integer conversion");
        return;
    }

    if (from->kind == to->kind && from->is_unsigned == to->is_unsigned)
        return;

    if (is_integer(from) && is_integer(to)) {
        if (to->kind == TY_BOOL)
            return;
        // Constant-fit suppression: if the value is known to fit, stay silent.
        if (node_int_const_fits(vm, expr, to))
            return;
        if (from->size > to->size) {
            // Narrowing: integer -> smaller integer.
            warn_tok(
                vm, tok, CCCC_WARN_CONVERSION,
                "implicit conversion loses integer precision: %s to %s",
                cc_type_spelling(vm, unqualified(vm, from)),
                cc_type_spelling(vm, unqualified(vm, to)));
        } else if (from->is_unsigned != to->is_unsigned) {
            // Same-size (or widening) but signedness change.
            warn_tok(vm, tok, CCCC_WARN_SIGN_CONVERSION,
                     "implicit conversion changes signedness");
        }
        return;
    }

    if (is_flonum(from) || is_flonum(to)) {
        if (is_integer(to)) {
            // float -> integer (value always truncated).
            warn_tok(vm, tok, CCCC_WARN_FLOAT_CONVERSION,
                     "implicit conversion from floating-point to integer");
        } else if (is_integer(from)) {
            // integer -> float (may lose precision for large integers).
            warn_tok(vm, tok, CCCC_WARN_FLOAT_CONVERSION,
                     "implicit conversion from integer to floating-point");
        } else if (is_flonum(from) && is_flonum(to) && from->size > to->size) {
            // float narrowing: double -> float, long double -> double/float.
            warn_tok(vm, tok, CCCC_WARN_FLOAT_CONVERSION,
                     "implicit conversion loses floating-point precision");
        }
    }
}

// Check for a signed/unsigned comparison mismatch BEFORE usual_arith_conv
// normalises signedness away.  Both operands must be integers after promotion.
// Constant non-negative operands are exempted (e.g. `x < 5` is quiet).
static void check_sign_compare(VirtualMachine *vm, Node *lhs, Node *rhs,
                               Token *tok) {
    if (!is_integer(lhs->ty) || !is_integer(rhs->ty))
        return;
    // Apply integer promotion to reflect what the comparison actually uses.
    bool lhs_unsigned = promoted_type(lhs)->is_unsigned;
    bool rhs_unsigned = promoted_type(rhs)->is_unsigned;
    if (lhs_unsigned == rhs_unsigned)
        return;
    // Suppress when one operand is a non-negative integer constant.
    if (lhs->kind == ND_NUM && lhs->val >= 0)
        return;
    if (rhs->kind == ND_NUM && rhs->val >= 0)
        return;
    warn_tok(vm, tok, CCCC_WARN_SIGN_COMPARE,
             "comparison of integers with different signs");
}

// A struct or union with a const member at any depth is not a modifiable
// lvalue (C23 6.3.3.1).
bool cc_has_const_member(Type *ty) {
    while (ty && (ty->kind == TY_ARRAY || ty->kind == TY_VLA))
        ty = ty->base;
    if (!ty || (ty->kind != TY_STRUCT && ty->kind != TY_UNION))
        return false;
    for (Member *m = type_agg(ty)->members; m; m = m->next) {
        Type *mt = m->ty;
        while (mt && (mt->kind == TY_ARRAY || mt->kind == TY_VLA)) {
            if (mt->is_const)
                return true;
            mt = mt->base;
        }
        if (mt && (mt->is_const || cc_has_const_member(mt)))
            return true;
    }
    return false;
}

static bool lhs_targets_initializing_var(Node *node, Obj *var) {
    if (!node || !var)
        return false;
    switch (node->kind) {
        case ND_VAR:
        case ND_VLA_PTR:
            return node->var == var;
        case ND_MEMBER:
        case ND_DEREF:
            return lhs_targets_initializing_var(node->lhs, var);
        case ND_ADD:
        case ND_SUB:
            return lhs_targets_initializing_var(node->lhs, var) ||
                   lhs_targets_initializing_var(node->rhs, var);
        case ND_CAST:
            return lhs_targets_initializing_var(node->lhs, var);
        default:
            return false;
    }
}

Type *flexible_declared_type(Type *ty) {
    while (ty->origin && (ty->kind == TY_STRUCT || ty->kind == TY_UNION) &&
           ty->is_flexible) {
        Member *last = type_agg(ty)->members;
        while (last && last->next)
            last = last->next;
        if (!last || last->ty->kind != TY_ARRAY || last->ty->array_len <= 0)
            break;
        ty = ty->origin;
    }
    return ty;
}

// A _Float16 value is its 16-bit pattern, so arithmetic and comparisons run in
// float and the result is rounded back to _Float16: each operation rounds once.
static Node *float16_to_float(VirtualMachine *vm, Node *n) {
    return is_float16(n->ty) ? new_cast(vm, n, ty_float) : n;
}

static bool float16_operand_ok(Type *ty) {
    return is_float16(ty) || is_numeric(ty) || is_complex(ty);
}

// Convert the operands of a binary node for evaluation. Returns true when the
// result type is _Float16, so the caller rounds the float result back.
static bool float16_binary_operands(VirtualMachine *vm, Node *node) {
    Type *lt = node->lhs->ty;
    Type *rt = node->rhs->ty;
    if (!float16_operand_ok(lt) || !float16_operand_ok(rt))
        error_tok(vm, node->tok,
                  "invalid operands to binary expression (_Float16)");
    bool half = !is_complex(lt) && !is_complex(rt) &&
                is_float16(get_common_type(vm, lt, rt));
    if (half) {
        if (!is_float16(lt))
            node->lhs = new_cast(vm, node->lhs, ty_float16);
        if (!is_float16(rt))
            node->rhs = new_cast(vm, node->rhs, ty_float16);
    }
    node->lhs = float16_to_float(vm, node->lhs);
    node->rhs = float16_to_float(vm, node->rhs);
    return half;
}

// The node becomes `(_Float16)(<its float form>)`; parents keep their pointer.
static void float16_round_result(VirtualMachine *vm, Node *node) {
    Node *inner = node_clone(vm, node);
    inner->ty   = ty_float;
    node->kind  = ND_CAST;
    node->lhs   = inner;
    node->rhs   = NULL;
    node->ty    = copy_type(vm, ty_float16);
}

// Rewrites a node with a _Float16 operand into float arithmetic. True when the
// node is fully typed and add_type is done with it.
static bool lower_float16_operands(VirtualMachine *vm, Node *node) {
    Node *c = node_ctl(node)->cond;
    if (c && is_float16(c->ty) && node->kind != ND_SWITCH)
        node_ctl_mut(vm, node)->cond = new_cast(vm, c, ty_bool);

    bool l = node->lhs && is_float16(node->lhs->ty);
    bool r = node->rhs && is_float16(node->rhs->ty);
    if (!l && !r)
        return false;

    switch (node->kind) {
        case ND_ADD:
        case ND_SUB:
        case ND_MUL:
        case ND_DIV:
            if (float16_binary_operands(vm, node)) {
                node->ty = ty_float;
                float16_round_result(vm, node);
            } else {
                usual_arith_conv(vm, &node->lhs, &node->rhs);
                node->ty = node->lhs->ty;
            }
            return true;
        case ND_EQ:
        case ND_NE:
        case ND_LT:
        case ND_LE:
            float16_binary_operands(vm, node);
            usual_arith_conv(vm, &node->lhs, &node->rhs);
            node->ty = ty_int;
            return true;
        case ND_NEG:
            node->lhs = float16_to_float(vm, node->lhs);
            node->ty  = ty_float;
            float16_round_result(vm, node);
            return true;
        case ND_NOT:
        case ND_LOGAND:
        case ND_LOGOR:
            if (l)
                node->lhs = new_cast(vm, node->lhs, ty_bool);
            if (r)
                node->rhs = new_cast(vm, node->rhs, ty_bool);
            node->ty = ty_int;
            return true;
        case ND_ASSIGN:
        case ND_COMMA:
        case ND_RETURN:
        case ND_CAST:
        case ND_EXPR_STMT:
        case ND_ADDR:
        case ND_ASTORE:
        case ND_EXCH:
            return false;
        default:
            error_tok(vm, node->tok, "invalid operand of type _Float16");
    }
    return false;
}

// A value copied whole and not converted: a struct, a union or a vector.
static bool is_aggregate(Type *ty) {
    return ty->kind == TY_STRUCT || ty->kind == TY_UNION || ty->is_vector;
}

// The scalar pairs with no conversion between them (C23 6.3 and 6.5.5): a
// floating value and a pointer, and nullptr_t to anything but a pointer or bool.
static bool scalars_convert(Type *from, Type *to) {
    bool from_addr = from->kind == TY_PTR || from->kind == TY_ARRAY ||
                     from->kind == TY_VLA || from->kind == TY_FUNC ||
                     from->kind == TY_BLOCK;
    bool to_addr = to->kind == TY_PTR || to->kind == TY_BLOCK;
    if (to_addr &&
        (is_flonum(from) || is_decimal(from) || is_complex(from)))
        return false;
    if (from_addr && (is_flonum(to) || is_decimal(to) || is_complex(to)))
        return false;
    return from->kind != TY_NULLPTR_T || to->kind == TY_NULLPTR_T || to_addr ||
           to->kind == TY_BOOL || to->kind == TY_VOID;
}

bool aggregate_compatible(VirtualMachine *vm, Node *value, Type *to) {
    Type *from = is_dependent(value->ty) ? NULL : value->ty;
    if (!from || !to || from->kind == TY_ERROR || to->kind == TY_ERROR)
        return true;
    if (!is_aggregate(from) && !is_aggregate(to))
        return scalars_convert(from, to);
    // A vector converted to a pointer is refused where it decays.
    if (from->is_vector && to->kind == TY_PTR)
        return true;
    return is_aggregate(from) && is_aggregate(to) &&
           (is_compatible(unqualified(vm, from), unqualified(vm, to)) ||
            adopt_mask_type(vm, value, to));
}

Node *cc_defer_conversion(VirtualMachine *vm, Node *expr, Type *to,
                          AggrConv conv, int arg) {
    add_type(vm, expr);
    if (!is_dependent(expr->ty))
        return expr;
    Node *cast = new_cast(vm, expr, to);
    Node *call = cc_find_dependent_call(expr);
    if (call)
        cast->tok = call->tok;
    node_misc_mut(vm, cast)->pending_conv = conv + 1;
    node_misc_mut(vm, cast)->pending_arg  = arg;
    return cast;
}

Node *cc_settle_conversion(VirtualMachine *vm, Node *cast) {
    AggrConv conv  = node_misc(cast)->pending_conv - 1;
    Node    *value = cast->lhs;
    Type    *to    = cast->ty;
    node_misc_mut(vm, cast)->pending_conv = 0;

    require_complete_value(vm, value);
    if (value->ty->kind == TY_VOID)
        error_tok(vm, cast->tok, "void value not ignored as it ought to be");
    if (conv == AGGR_ARG) {
        if (!aggregate_compatible(vm, value, to)) {
            int arg = node_misc(cast)->pending_arg;
            if (!vm->collect_errors ||
                !error_tok_recover(vm, cast->tok,
                                   "incompatible type for argument %d", arg))
                error_tok(vm, cast->tok, "incompatible type for argument %d",
                          arg);
            cast->ty = ty_error;
            return cast;
        }
    } else if (!(conv == AGGR_CAST &&
                 (value->ty->is_vector || to->is_vector)) &&
               !check_aggregate_conversion(vm, value, to, cast->tok, conv)) {
        cast->ty = ty_error;
        return cast;
    }

    // A struct or union is passed as it is, with no cast.
    if (is_aggregate(to)) {
        Node *next = cast->next;
        Node *kept = conv == AGGR_CAST ? vector_cast(vm, value, to, cast->tok)
                                       : NULL;
        node_assign(vm, cast, kept ? kept : value);
        cast->next = next;
    } else if (conv != AGGR_CAST) {
        warn_implicit_conversion(vm, value, to, cast->tok);
    }
    return cast;
}

char *cc_type_spelling(VirtualMachine *vm, Type *ty) {
    char  *buf  = NULL;
    size_t size = 0;
    FILE  *f    = open_memstream(&buf, &size);
    if (!f)
        return "?";
    if (ty->is_vector) {
        // Unlike scalars, vectors of these types do not convert implicitly.
        fprintf(f, "__vector(%d) %s", ty->array_len,
                ty->base->is_signed_char ? "signed " : "");
        cc_dump_type(f, ty->base);
        if (ty->base->is_long_long)
            fprintf(f, " long");
    } else {
        cc_dump_type(f, ty);
    }
    fclose(f);
    char *result = arena_alloc(&vm->compiler.parser_arena, size + 1);
    memcpy(result, buf, size);
    result[size] = '\0';
    free(buf);
    return result;
}

static void require_condition(VirtualMachine *vm, Node *node, Token *tok) {
    require_value(vm, node);
    if (node->ty && is_aggregate(node->ty))
        error_tok(vm, tok, "expected a scalar, not a value of type '%s'",
                  cc_type_spelling(vm, node->ty));
}

static void require_switch_value(VirtualMachine *vm, Node *node, Token *tok) {
    require_value(vm, node);
    if (node->ty && !is_integer(node->ty) && !is_dependent(node->ty) &&
        !is_error_type(node->ty))
        error_tok(vm, tok, "switch needs an integer, not a value of type '%s'",
                  cc_type_spelling(vm, node->ty));
}

void check_condition_operands(VirtualMachine *vm, Node *node) {
    Node *cond = node_ctl(node)->cond;
    switch (node->kind) {
        case ND_NOT:
        case ND_LOGAND:
        case ND_LOGOR:
            require_condition(vm, node->lhs, node->tok);
            if (node->rhs)
                require_condition(vm, node->rhs, node->tok);
            return;
        case ND_COND:
        case ND_IF:
        case ND_FOR:
        case ND_DO:
            if (cond)
                require_condition(vm, cond, node->tok);
            return;
        case ND_SWITCH:
            require_switch_value(vm, cond, node->tok);
            return;
        default:
            return;
    }
}

bool check_aggregate_conversion(VirtualMachine *vm, Node *value, Type *to,
                                Token *tok, AggrConv conv) {
    if (aggregate_compatible(vm, value, to))
        return true;
    Type *from = value->ty;
    static const char *const formats[] = {
        [AGGR_ASSIGN] =
            "incompatible types when assigning to type '%s' from type '%s'",
        [AGGR_INIT] =
            "incompatible types when initializing type '%s' using type '%s'",
        [AGGR_RETURN] =
            "incompatible types when returning type '%s' but '%s' was expected",
        [AGGR_CAST] = "invalid cast to type '%s' from type '%s'",
    };
    char *a = cc_type_spelling(vm, conv == AGGR_RETURN ? from : to);
    char *b = cc_type_spelling(vm, conv == AGGR_RETURN ? to : from);
    if (!vm->collect_errors ||
        !error_tok_recover(vm, tok, (char *)formats[conv], a, b))
        error_tok(vm, tok, (char *)formats[conv], a, b);
    return false;
}

// The type of a value read from or written to an atomic object of type `obj`.
Type *atomic_value_type(VirtualMachine *vm, Type *obj) {
    Type *ty = unqualified(vm, obj);
    // A typedef such as atomic_int would spell the value as atomic.
    for (Type *o = ty->origin; o; o = o->origin)
        if (o->is_atomic && !is_struct_or_union(ty)) {
            ty         = copy_type(vm, ty);
            ty->origin = NULL;
            break;
        }
    return ty;
}

// A native build needs the macros of src/shims/atomic/object.c.
static void note_atomic_object(VirtualMachine *vm, Type *obj) {
    if (!atomic_in_register(obj))
        vm->compiler.atomic_objects = true;
}

// `value` converted as if assigned to the object an atomic builtin writes.
static Node *atomic_operand(VirtualMachine *vm, Node *value, Type *obj,
                            Token *tok) {
    obj = atomic_value_type(vm, obj);
    if (is_dependent(value->ty))
        return cc_defer_conversion(vm, value, obj, AGGR_ASSIGN, 0);
    require_complete_value(vm, value);
    if (obj->kind == TY_VOID ||
        !check_aggregate_conversion(vm, value, obj, tok, AGGR_ASSIGN) ||
        is_aggregate(obj))
        return value;
    warn_implicit_conversion(vm, value, obj, value->tok);
    return new_cast(vm, value, obj);
}

// Whether the type of `node` is unknown until a comptime call below it expands.
// An operand that only gets tested, discarded or converted does not count.
static bool depends_on_comptime(Node *node) {
    Node *l = node->lhs, *r = node->rhs;
    bool  lhs = l && is_dependent(l->ty), rhs = r && is_dependent(r->ty);
    switch (node->kind) {
        case ND_ADD:
        case ND_SUB:
        case ND_MUL:
        case ND_DIV:
        case ND_MOD:
        case ND_BITAND:
        case ND_BITOR:
        case ND_BITXOR:
        case ND_SHL:
        case ND_SHR:
        case ND_EQ:
        case ND_NE:
        case ND_LT:
        case ND_LE:
            return lhs || rhs;
        case ND_NEG:
        case ND_BITNOT:
        case ND_ADDR:
        case ND_DEREF:
        case ND_MEMBER:
        case ND_ASSIGN:
        case ND_EXCH:
        case ND_ALOAD:
        case ND_ASTORE:
            return lhs;
        case ND_COMMA:
            return rhs;
        case ND_COND:
            return is_dependent(node_ctl(node)->then->ty) ||
                   is_dependent(node_ctl(node)->els->ty);
        default:
            return false;
    }
}

void add_type(VirtualMachine *vm, Node *node) {
    if (!node || (node->ty && node->kind != ND_COMPLEX))
        return;
    cc_stack_check(vm, node->tok);

    add_type(vm, node->lhs);
    add_type(vm, node->rhs);
    add_type(vm, node_ctl(node)->cond);
    add_type(vm, node_ctl(node)->then);
    add_type(vm, node_ctl(node)->els);
    add_type(vm, node_ctl(node)->init);
    add_type(vm, node_ctl(node)->inc);

    for (Node *n = node->body; n; n = n->next)
        add_type(vm, n);
    for (Node *n2 = node->args; n2; n2 = n2->next)
        add_type(vm, n2);

    // Propagate error type from operands - prevents cascading errors
    if ((node->lhs && node->lhs->ty && is_error_type(node->lhs->ty)) ||
        (node->rhs && node->rhs->ty && is_error_type(node->rhs->ty)) ||
        (node_ctl(node)->cond && node_ctl(node)->cond->ty &&
         is_error_type(node_ctl(node)->cond->ty))) {
        node->ty = ty_error;
        return;
    }

    if (depends_on_comptime(node)) {
        node->ty = ty_comptime;
        return;
    }

    check_condition_operands(vm, node);
    if (lower_float16_operands(vm, node))
        return;

    switch (node->kind) {
        case ND_ASSIGN:
        case ND_COMMA:
            require_complete_value(vm, node->lhs);
            require_complete_value(vm, node->rhs);
            break;
        case ND_COND:
            require_complete_value(vm, node_ctl(node)->then);
            require_complete_value(vm, node_ctl(node)->els);
            break;
        case ND_EXPR_STMT:
            require_complete_value(vm, node->lhs);
            break;
        default:
            break;
    }

    switch (node->kind) {
        case ND_NUM:
            // Parser already sets the correct type from token (ty_double
            // for 3.14, etc.) Don't override it here!
            return;
        case ND_COMPLEX:
            if (node->val == 0) {
                node->ty =
                    complex_type_for(vm, node->ty ? node->ty->base : ty_double);
                if (node->lhs)
                    node->lhs = new_cast(vm, node->lhs, node->ty->base);
                if (node->rhs)
                    node->rhs = new_cast(vm, node->rhs, node->ty->base);
            } else if (node->val == 1 || node->val == 2) {
                if (!is_complex(node->lhs->ty))
                    node->lhs =
                        new_cast(vm, node->lhs, complex_type_for(vm, node->ty));
            } else if (node->val == 3) {
                if (!is_complex(node->lhs->ty))
                    node->lhs = new_cast(vm, node->lhs, node->ty);
            }
            return;
        case ND_ADD:
        case ND_SUB:
        case ND_MUL:
        case ND_DIV:
        case ND_MOD:
        case ND_BITAND:
        case ND_BITOR:
        case ND_BITXOR:
            usual_arith_conv(vm, &node->lhs, &node->rhs);
            node->ty = node->lhs->ty;
            return;
        case ND_NEG: {
            Type *ty = get_common_type(vm, ty_int, promoted_type(node->lhs));
            // A narrow _BitInt is not promoted.
            if (node->lhs->ty->decl_align || node->lhs->ty->kind == TY_BITINT)
                ty = get_common_type(vm, node->lhs->ty, node->lhs->ty);
            node->lhs = new_cast(vm, node->lhs, ty);
            node->ty  = ty;
            return;
        }
        case ND_ASSIGN:
            // a TY_VLA lvalue is rejected the same way TY_ARRAY is
            // above (e.g. `v[1] = w[2];` where each side is itself a VLA row
            // in a multi-dimensional VLA -- whole-row assignment must error
            // "not an lvalue", matching the TY_ARRAY case). ND_VLA_PTR is
            // excluded: it carries its variable's own TY_VLA type (see the
            // ND_VLA_PTR case below in this same function) and every VLA
            // declaration lowers to `ND_ASSIGN(new_vla_ptr(var), alloca(...))`
            // (parse.c) -- without this exclusion every VLA declaration
            // would become a compile error.
            if ((node->lhs->ty->kind == TY_ARRAY && !node->lhs->ty->is_vector) ||
                (node->lhs->ty->kind == TY_VLA &&
                 node->lhs->kind != ND_VLA_PTR)) {
                if (vm->collect_errors &&
                    error_tok_recover(vm, node->lhs->tok, "not an lvalue")) {
                    node->ty = ty_error;
                    return;
                }
                error_tok(vm, node->lhs->tok, "not an lvalue");
            }
            // Check for const-correctness
            // Allow initialization (when initializing_var is set and matches)
            bool is_initialization = lhs_targets_initializing_var(
                node->lhs, vm->compiler.initializing_var);

            if ((node->lhs->ty->is_const || cc_has_const_member(node->lhs->ty)) &&
                !is_initialization) {
                const char *msg =
                    node->lhs->ty->is_const
                        ? "cannot assign to const-qualified variable"
                        : "cannot assign to a struct or union with a "
                          "const-qualified member";
                if (vm->collect_errors &&
                    error_tok_recover(vm, node->lhs->tok, "%s", msg)) {
                    node->ty = ty_error;
                    return;
                }
                error_tok(vm, node->lhs->tok, "%s", msg);
            }
            if (node->rhs && is_dependent(node->rhs->ty)) {
                node->rhs = cc_defer_conversion(
                    vm, node->rhs, node->lhs->ty,
                    is_initialization ? AGGR_INIT : AGGR_ASSIGN, 0);
                node->ty = unqualified(vm, node->lhs->ty);
                return;
            }
            if (node->rhs &&
                !check_aggregate_conversion(vm, node->rhs, node->lhs->ty,
                                            node->tok, AGGR_ASSIGN)) {
                node->ty = ty_error;
                return;
            }
            if (!is_aggregate(node->lhs->ty)) {
                warn_implicit_conversion(vm, node->rhs, node->lhs->ty,
                                         node->lhs->tok);
                node->rhs = new_cast(vm, node->rhs, node->lhs->ty);
            }
            node->ty = unqualified(vm, node->lhs->ty);
            return;
        case ND_EQ:
        case ND_NE:
            if (is_complex(node->lhs->ty) || is_complex(node->rhs->ty)) {
                usual_arith_conv(vm, &node->lhs, &node->rhs);
                node->ty = ty_int;
                return;
            }
            check_sign_compare(vm, node->lhs, node->rhs, node->tok);
            warn_distinct_pointer_compare(vm, node);
            usual_arith_conv(vm, &node->lhs, &node->rhs);
            node->ty = ty_int;
            return;
        case ND_LT:
        case ND_LE:
            if (is_complex(node->lhs->ty) || is_complex(node->rhs->ty))
                error_tok(
                    vm, node->tok,
                    "ordered comparison of complex values is not supported");
            check_sign_compare(vm, node->lhs, node->rhs, node->tok);
            warn_distinct_pointer_compare(vm, node);
            usual_arith_conv(vm, &node->lhs, &node->rhs);
            node->ty = ty_int;
            return;
        case ND_FUNCALL:
            node->ty = unqualified(vm, node->func_ty->return_ty);
            return;
        case ND_NOT:
        case ND_LOGOR:
        case ND_LOGAND:
            node->ty = ty_int;
            return;
        case ND_BITNOT:
            node->lhs = promote_operand(vm, node->lhs);
            node->ty  = unqualified(vm, node->lhs->ty);
            return;
        case ND_SHL:
        case ND_SHR:
            node->lhs = promote_operand(vm, node->lhs);
            node->ty  = unqualified(vm, node->lhs->ty);
            return;
        case ND_VAR:
        case ND_VLA_PTR:
            node->ty = flexible_declared_type(node->var->ty);
            // Function-to-pointer decay: when a function name is used as a
            // value, it decays to a pointer to that function
            if (node->var->ty->kind == TY_FUNC) {
                node->ty = pointer_to(vm, node->var->ty);
            }
            return;
        case ND_COND: {
            Type *t = node_ctl(node)->then->ty;
            Type *e = node_ctl(node)->els->ty;
            bool t_ptr = (t->base && !t->is_vector) || t->kind == TY_FUNC;
            bool e_ptr = (e->base && !e->is_vector) || e->kind == TY_FUNC;
            if (t->kind == TY_VOID || e->kind == TY_VOID) {
                node->ty = ty_void;
            } else if ((t_ptr || e_ptr) && !t->is_vector && !e->is_vector) {
                // C11 6.5.15p6/7: when one arm is a pointer and the other is a
                // null pointer constant (or nullptr_t), or both arms are
                // pointers, the conditional has a pointer type.  Resolve to
                // that pointer type and cast both arms to it, so codegen never
                // integer-truncates a 64-bit pointer down to int.
                Type *tp = !t_ptr ? NULL
                           : t->kind == TY_ARRAY
                               ? pointer_to(vm, node_ctl(node)->then->ty->base)
                           : t->kind == TY_FUNC  ? pointer_to(vm, t)
                                                 : t;
                Type *ep = !e_ptr ? NULL
                           : e->kind == TY_ARRAY
                               ? pointer_to(vm, node_ctl(node)->els->ty->base)
                           : e->kind == TY_FUNC  ? pointer_to(vm, e)
                                                 : e;
                Type *pty;
                if (tp && ep && tp->kind == TY_PTR && ep->kind == TY_PTR) {
                    if (is_null_ptr_const(vm, node_ctl(node)->els))
                        pty = tp;
                    else if (is_null_ptr_const(vm, node_ctl(node)->then))
                        pty = ep;
                    else
                        pty = pointer_to(
                            vm, cond_pointee(vm, node->tok, tp->base, ep->base));
                } else {
                    pty = tp ? tp : ep;
                }
                pty        = unqualified(vm, pty);
                node_ctl_mut(vm, node)->then =
                    new_cast(vm, node_ctl(node)->then, pty);
                node_ctl_mut(vm, node)->els =
                    new_cast(vm, node_ctl(node)->els, pty);
                node->ty   = pty;
            } else if (t->kind != TY_ERROR && e->kind != TY_ERROR &&
                       (is_aggregate(t) || is_aggregate(e)) &&
                       !aggregate_compatible(vm, node_ctl(node)->els, t)) {
                if (!vm->collect_errors ||
                    !error_tok_recover(vm, node->tok,
                                       "type mismatch in conditional "
                                       "expression"))
                    error_tok(vm, node->tok,
                              "type mismatch in conditional expression");
                node->ty = ty_error;
            } else if (t->is_vector) {
                node->ty = unqualified(vm, t);
            } else {
                usual_arith_conv(vm, &node_ctl_mut(vm, node)->then,
                                 &node_ctl_mut(vm, node)->els);
                node->ty = node_ctl(node)->then->ty;
            }
            return;
        }
        case ND_COMMA:
            // A compound literal is an lvalue of its qualified type.
            node->ty = !node->is_user_comma && node->rhs->kind == ND_VAR &&
                               node->rhs->var->is_compound_literal
                           ? node->rhs->ty
                           : unqualified(vm, node->rhs->ty);
            return;
        case ND_MEMBER:
            node->ty = node->member->ty;
            // If the struct/union is const, propagate const to member access
            if (node->lhs && node->lhs->ty && node->lhs->ty->is_const) {
                node->ty           = copy_type(vm, node->ty);
                node->ty->is_const = true;
            }
            return;
        case ND_ADDR: {
            Type *ty = node->lhs->ty;
            // neither TY_ARRAY nor TY_VLA decays here
            // `pointer_to(ty)` is the standard `T (*)[N]`/`int (*)[n]` shape
            // (verified against real gcc/clang: `&a+1`/`&v+1` strides the
            // whole array/row, and `sizeof(*p)` is the array/row size), not
            // `pointer_to(ty->base)`. This used to decay TY_ARRAY the way an
            // ordinary array-to-pointer decay does elsewhere -- chibicc
            // legacy, non-standard, and unrelated to that decay (which
            // happens for a *bare* array name, not for `&a`; see ND_VAR in
            // codegen.c). `&a` producing `T *` instead of `T (*)[N]` made
            // `&a+1` stride one element instead of the whole array (measured:
            // 4 instead of 12 for `int a[3]`) -- found alongside,
            // fixed here as its own ticket. The value side needed no change:
            // gen_addr's ND_VAR case already returns the array's own base
            // address (arrays don't have a separate frame-slot-holds-a-
            // pointer indirection the way a VLA's alloca'd pointer does).
            // A function's name already has the pointer type here.
            bool is_function = node->lhs->kind == ND_VAR &&
                               node->lhs->var->ty->kind == TY_FUNC;
            node->ty = is_function ? ty : pointer_to(vm, ty);
            return;
        }
        case ND_DEREF:
            if (!node->lhs->ty->base) {
                if (vm->collect_errors &&
                    error_tok_recover(vm, node->tok,
                                      "invalid pointer dereference")) {
                    node->ty = ty_error;
                    return;
                }
                error_tok(vm, node->tok, "invalid pointer dereference");
            }
            if (node->lhs->ty->base->kind == TY_VOID) {
                if (vm->collect_errors &&
                    error_tok_recover(vm, node->tok,
                                      "dereferencing a void pointer")) {
                    node->ty = ty_error;
                    return;
                }
                error_tok(vm, node->tok, "dereferencing a void pointer");
            }

            // Dereferencing preserves the const-ness of the pointee
            node->ty = node->lhs->ty->base;
            return;
        case ND_STMT_EXPR:
            node->ty = ty_void;
            if (node->body) {
                Node *stmt = node->body;
                // The block cc_stmt_expr_body() keeps until its value expands.
                if (stmt->kind == ND_BLOCK && !stmt->next &&
                    node_ctl(stmt)->cleanup_vars)
                    stmt = stmt->body;
                bool kept = stmt != node->body;
                while (stmt->next)
                    stmt = stmt->next;
                if (stmt->kind == ND_EXPR_STMT &&
                    (!kept || is_dependent(stmt->lhs->ty)))
                    node->ty = unqualified(vm, stmt->lhs->ty);
            }
            return;
        case ND_LABEL_VAL:
            node->ty = pointer_to(vm, ty_void);
            return;
        case ND_CAS:
            add_type(vm, node_atom(node)->cas_addr);
            add_type(vm, node_atom(node)->cas_old);
            add_type(vm, node_atom(node)->cas_new);
            cc_reject_dependent(vm, node_atom(node)->cas_addr);
            cc_reject_dependent(vm, node_atom(node)->cas_old);
            node->ty = ty_bool;

            if (node_atom(node)->cas_addr->ty->kind != TY_PTR)
                error_tok(vm, node_atom(node)->cas_addr->tok,
                          "pointer expected");
            if (node_atom(node)->cas_old->ty->kind != TY_PTR)
                error_tok(vm, node_atom(node)->cas_old->tok,
                          "pointer expected");
            note_atomic_object(vm, node_atom(node)->cas_addr->ty->base);
            node_atom_mut(vm, node)->cas_new =
                atomic_operand(vm, node_atom(node)->cas_new,
                               node_atom(node)->cas_addr->ty->base, node->tok);
            return;
        case ND_EXCH:
            if (node->lhs->ty->kind != TY_PTR)
                error_tok(vm, node->lhs->tok, "pointer expected");
            note_atomic_object(vm, node->lhs->ty->base);
            node->rhs =
                atomic_operand(vm, node->rhs, node->lhs->ty->base, node->tok);
            node->ty = atomic_value_type(vm, node->lhs->ty->base);
            return;
        case ND_ALOAD:
            add_type(vm, node->lhs);
            if (node->lhs->ty->kind != TY_PTR)
                error_tok(vm, node->lhs->tok,
                          "__builtin_atomic_load: pointer expected");
            node->ty = atomic_value_type(vm, node->lhs->ty->base);
            return;
        case ND_ASTORE:
            add_type(vm, node->lhs);
            add_type(vm, node->rhs);
            if (node->lhs->ty->kind != TY_PTR)
                error_tok(vm, node->lhs->tok,
                          "__builtin_atomic_store: pointer expected");
            node->rhs =
                atomic_operand(vm, node->rhs, node->lhs->ty->base, node->tok);
            node->ty = atomic_value_type(vm, node->lhs->ty->base);
            return;
        case ND_FENCE:
            add_type(vm, node->lhs);
            if (!is_integer(node->lhs->ty))
                error_tok(vm, node->lhs->tok,
                          "%s: memory order must be an integer expression",
                          node->val ? "__builtin_atomic_signal_fence"
                                    : "__builtin_atomic_thread_fence");
            node->ty = ty_void;
            return;
        case ND_BLOCK_LITERAL:
            // Block literal type is already set during parsing (TY_BLOCK)
            // If not set, infer from block_fn
            if (!node->ty && node_misc(node)->block_fn &&
                node_misc(node)->block_fn->ty) {
                node->ty =
                    block_type(vm, node_misc(node)->block_fn->ty->return_ty,
                               node_misc(node)->block_fn->ty->params);
            }
            return;
        case ND_BLOCK_CALL:
            // Block call returns the block's return type
            add_type(vm, node->lhs);
            if (node->lhs->ty && node->lhs->ty->kind == TY_BLOCK) {
                node->ty = node->lhs->ty->return_ty ? node->lhs->ty->return_ty
                                                    : ty_void;
            } else {
                node->ty = ty_int; // Fallback
            }
            return;
        default:
            return;
    }
}
