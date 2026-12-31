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

// Serialization: expressions -- operator precedence/spelling,
// serialize_expr_raw's statement-expression bridge helpers, string
// literal escaping, block-capture/nested-env references, atomics,
// comma chains, _BitInt masking.
#include "codegen_internal.h" // is_extern_func_name
#include "parse_internal.h"   // node_has_side_effects
#include "serialize_internal.h"
#include "shims.h"
#include "host.h"

// Operator precedence (higher = binds tighter)
static int get_precedence(NodeKind kind) {
    switch (kind) {
        case ND_COMMA:
            return 1;
        case ND_ASSIGN:
            return 2;
        case ND_COND:
            return 3;
        case ND_LOGOR:
            return 4;
        case ND_LOGAND:
            return 5;
        case ND_BITOR:
            return 6;
        case ND_BITXOR:
            return 7;
        case ND_BITAND:
            return 8;
        case ND_EQ:
        case ND_NE:
            return 9;
        case ND_LT:
        case ND_LE:
            return 10;
        case ND_SHL:
        case ND_SHR:
            return 11;
        case ND_ADD:
        case ND_SUB:
            return 12;
        case ND_MUL:
        case ND_DIV:
        case ND_MOD:
            return 13;
        case ND_NEG:
        case ND_NOT:
        case ND_BITNOT:
        case ND_ADDR:
        case ND_DEREF:
        case ND_CAST:
            return 14;
        case ND_FUNCALL:
        case ND_MEMBER:
            return 15;
        default:
            return 16;
    }
}

// Integer-conversion-rank table for the plain integer kinds, used by the
// ND_CAST suppression check.
static const int cccc_int_conv_rank[] = {
    [TY_BOOL] = 0, [TY_CHAR] = 1, [TY_SHORT] = 2, [TY_INT] = 3, [TY_LONG] = 4};

static bool is_ranked_int_kind(TypeKind k) {
    return k == TY_BOOL || k == TY_CHAR || k == TY_SHORT || k == TY_INT ||
           k == TY_LONG;
}

// Whether this cast to an integer type is left out of the output: it keeps the
// value, and arithmetic reads the operand as the same type without it. So
// `(long long)x << 32` and `~(unsigned)a_char` keep theirs.
static bool int_cast_is_redundant(const Node *cast) {
    Type *dst = cast->ty, *src = cast->lhs ? cast->lhs->ty : NULL;
    if (!dst || !src || !is_ranked_int_kind(dst->kind) ||
        !is_ranked_int_kind(src->kind))
        return false;
    int dst_rank = cccc_int_conv_rank[dst->kind];
    int src_rank = cccc_int_conv_rank[src->kind];
    return dst->is_unsigned == src->is_unsigned && dst_rank >= src_rank &&
           promotes_like(cast->lhs, dst);
}

static bool is_comparison_kind(NodeKind k) {
    return k == ND_EQ || k == ND_NE || k == ND_LT || k == ND_LE;
}

// Operand pairs gcc/clang's -Wparentheses flags when printed bare, though
// C's precedence already groups them the way the AST does.
static bool clarity_parens_wanted(NodeKind parent, NodeKind child) {
    switch (parent) {
        case ND_BITAND:
        case ND_BITOR:
        case ND_BITXOR:
            return is_comparison_kind(child) || child == ND_ADD ||
                   child == ND_SUB ||
                   (parent != ND_BITAND &&
                    (child == ND_BITAND ||
                     (parent == ND_BITOR && child == ND_BITXOR)));
        case ND_LOGOR:
            return child == ND_LOGAND;
        case ND_SHL:
        case ND_SHR:
            return child == ND_ADD || child == ND_SUB;
        case ND_EQ:
        case ND_NE:
        case ND_LT:
        case ND_LE:
            return is_comparison_kind(child);
        default:
            return false;
    }
}

// Precedence to print `child` at as an operand of `parent`: raised past every
// binary operator when it needs clarity parentheses. A dropped widening cast
// forwards it to the cast's operand.
static int operand_prec(NodeKind parent, Node *child, int prec) {
    Node *n = child;
    while (n && n->kind == ND_CAST && int_cast_is_redundant(n))
        n = n->lhs;
    return n && clarity_parens_wanted(parent, n->kind) ? get_precedence(ND_CAST)
                                                       : prec;
}

// Get operator string for binary operations
static const char *get_binary_op_str(NodeKind kind) {
    switch (kind) {
        case ND_ADD:
            return "+";
        case ND_SUB:
            return "-";
        case ND_MUL:
            return "*";
        case ND_DIV:
            return "/";
        case ND_MOD:
            return "%";
        case ND_BITAND:
            return "&";
        case ND_BITOR:
            return "|";
        case ND_BITXOR:
            return "^";
        case ND_SHL:
            return "<<";
        case ND_SHR:
            return ">>";
        case ND_EQ:
            return "==";
        case ND_NE:
            return "!=";
        case ND_LT:
            return "<";
        case ND_LE:
            return "<=";
        case ND_LOGAND:
            return "&&";
        case ND_LOGOR:
            return "||";
        case ND_ASSIGN:
            return "=";
        case ND_COMMA:
            return ",";
        default:
            return "?";
    }
}

// Get operator string for unary operations
static const char *get_unary_op_str(NodeKind kind) {
    switch (kind) {
        case ND_NEG:
            return "-";
        case ND_NOT:
            return "!";
        case ND_BITNOT:
            return "~";
        case ND_ADDR:
            return "&";
        case ND_DEREF:
            return "*";
        default:
            return "?";
    }
}

// usual_arith_conv (src/core/type.c) casts BOTH operands of a pointer
// +/- integer expression to the same pointer type before new_add()/
// new_sub() (src/parse.c) return -- so by the time serialize_expr() sees an
// ND_ADD/ND_SUB node, node->lhs->ty and node->rhs->ty are indistinguishable
// (both TY_PTR). The scaled byte offset new_add()/new_sub() baked in
// (`rhs *= sizeof(*ptr)`) is only recoverable by peeling back to the
// *pre-cast* operand -- these three helpers do that peeling and classify
// what's underneath. Do not rely on operand position (new_add() canonicalizes
// pointer-to-lhs).
// peels exactly ONE cast layer, not an unbounded
// chain -- usual_arith_conv()'s own bogus pointer-typed wrap (the one this
// helper exists to see past) is applied exactly once, directly around the
// scaled offset/pointer operand. A `while` loop here also peels *underneath*
// a second, genuinely meaningful cast the ORIGINAL guest source itself
// wrote -- e.g. `(char *)an_integer_variable`, an explicit integer-to-
// pointer conversion (threads.c's own `(int *)((char *)once_control +
// offsetof(pthread_once_t, __opaque))`, `once_control` a `long long`
// parameter) -- revealing the *pre-cast* integer operand and misclassifying
// a genuinely pointer-typed operand position as integer-ish, which fell
// through to the plain-arithmetic branch below and printed the RHS's own
// still-bogus pointer-typed cast unstripped: `(char *)x + (char *)(offset)`,
// an "invalid operands" error on two `char *`s (confirmed: reproduces with
// no cccc source involved at all, any `(char *)an_int_expr + offsetof(...)`
// pattern under a native build).
static Node *strip_casts(Node *n) {
    if (n && n->kind == ND_CAST && n->lhs)
        n = n->lhs;
    return n;
}

// node_has_side_effects() with each node's answer remembered, so a long chain
// around one effect is walked once, not once per level.
static bool seq_has_effects(SerializeContext *ctx, Node *n) {
    if (!n)
        return false;
    long long key = (long long)(intptr_t)n;
    void     *hit = hashmap_get_int(&ctx->seq_effects, key);
    if (hit)
        return hit == (void *)2;
    bool r;
    switch (n->kind) {
        case ND_ASSIGN:
        case ND_FUNCALL:
        case ND_BLOCK_CALL:
        case ND_MACRO_CALL:
        case ND_CAS:
        case ND_EXCH:
        case ND_ALOAD:
        case ND_ASTORE:
        case ND_FENCE:
        case ND_STMT_EXPR:
            r = true;
            break;
        default:
            r = seq_has_effects(ctx, n->lhs) || seq_has_effects(ctx, n->rhs) ||
                seq_has_effects(ctx, node_ctl(n)->cond) ||
                seq_has_effects(ctx, node_ctl(n)->then) ||
                seq_has_effects(ctx, node_ctl(n)->els);
            for (Node *a = n->args; !r && a; a = a->next)
                r = seq_has_effects(ctx, a);
    }
    // A leaf is as cheap to look at again, and is what a stack temporary
    // usually is.
    if (n->lhs || n->rhs || n->args || node_ctl(n)->cond ||
        node_ctl(n)->then || node_ctl(n)->els)
        hashmap_put_int(&ctx->seq_effects, key, r ? (void *)2 : (void *)1);
    return r;
}

// A node built on the stack or in a scratch array shares an address with the
// next one built there, so its remembered answer must not outlive it.
static void seq_forget(SerializeContext *ctx, Node *n) {
    hashmap_delete_int(&ctx->seq_effects, (long long)(intptr_t)n);
}

// A shift whose count is not a constant inside the operand's width.
static void serialize_atomic_fetch(FILE *f, VirtualMachine *vm,
                                   SerializeContext *ctx, Node *node,
                                   const char *fetch, Node *obj, Node *val,
                                   long long scale) {
    fprintf(f, "%s(", fetch);
    serialize_atomic_addr(f, vm, ctx, obj);
    fprintf(f, ", ");
    serialize_expr(f, vm, ctx, val, scale != 1 ? get_precedence(ND_CAST) : 2);
    if (scale != 1)
        fprintf(f, " * %lldLL", scale);
    fprintf(f, ", %s)", atomic_mo_name(node->atomic_mo, 2));
}

// The array and index of an `a[i]`, for --emit=cbmc: a checker cannot see that
// the pointer arithmetic it is lowered to leaves an array inside a struct.
static Node *array_subscript(Node *deref, Node **index) {
    Node *add = deref->lhs;
    if (deref->kind != ND_DEREF || !add || add->kind != ND_ADD || !deref->ty)
        return NULL;
    Node *array = add->lhs, *offset = add->rhs;
    while (array->kind == ND_CAST && array->lhs)
        array = array->lhs;
    while (offset->kind == ND_CAST && offset->lhs)
        offset = offset->lhs;
    if (!array->ty || array->ty->kind != TY_ARRAY || array->ty->is_vector ||
        offset->kind != ND_MUL)
        return NULL;
    Node *size = offset->rhs;
    while (size->kind == ND_CAST && size->lhs)
        size = size->lhs;
    if (size->kind != ND_NUM || size->val != array->ty->base->size ||
        !add->ty || add->ty->kind != TY_PTR ||
        add->ty->base->kind != array->ty->base->kind ||
        deref->ty->size != array->ty->base->size)
        return NULL;
    *index = offset->lhs;
    return array;
}

static bool shift_needs_vm_rule(Node *node) {
    Type *ty = node->ty;
    if (!ty || !is_integer(ty) || ty->size > 8)
        return false;
    Node *count = node->rhs;
    while (count->kind == ND_CAST && count->lhs)
        count = count->lhs;
    return !(count->kind == ND_NUM && count->val >= 0 &&
             count->val < ty->size * 8);
}

// An integer division whose divisor may be zero or -1. --lowered output
// has no shim to call.
static bool division_needs_vm_rule(SerializeContext *ctx, Node *node) {
    if ((node->kind != ND_DIV && node->kind != ND_MOD) || ctx->generated_only)
        return false;
    Type *ty = node->ty;
    if (!ty || !is_integer(ty) || ty->size > 8)
        return false;
    Node *d = node->rhs;
    while (d->kind == ND_CAST && d->lhs)
        d = d->lhs;
    return !(d->kind == ND_NUM && d->val != 0 && d->val != -1);
}

static bool node_is_pointerish(Node *n) {
    // TY_VLA decays the same as TY_ARRAY in pointer arithmetic (`v + 1`
    // on a VLA `v`) -- without it here, the ND_ADD/ND_SUB case below falls
    // through to plain binary arithmetic and adds two pointers together.
    return n && n->ty &&
           (n->ty->kind == TY_PTR || n->ty->kind == TY_ARRAY ||
            n->ty->kind == TY_VLA);
}

static bool node_is_integerish(Node *n) {
    return n && n->ty && is_integer(n->ty);
}

// Returns true if the node produces no output (effectively a no-op expression).
bool is_noop_expr(Node *node) {
    if (!node)
        return true;
    if (node->kind == ND_NULL_EXPR)
        return true;
    if (node->kind == ND_COMMA)
        return is_noop_expr(node->lhs) && is_noop_expr(node->rhs);
    return false;
}

// true if `node` is a compile-time-constant zero -- the only shape
// a `{0}` (or any all-zero) initializer's per-member stores ever produce
// (see ND_MEMZERO's own sibling stores in a lowered aggregate
// initializer). Unwraps ND_CAST since every such store's rhs is
// value-cast to the member's own type.
static bool expr_is_zero_constant(Node *node) {
    while (node && node->kind == ND_CAST)
        node = node->lhs;
    return node && node->kind == ND_NUM && node->val == 0;
}

// A store through `__opaque` (cccc's own byte image of a host-owned type)
// has no host spelling: the host type has no such member. Zero needs no
// store, because the object is zero-filled first.
static bool stores_through_host_opaque(SerializeContext *ctx, Node *node) {
    if (!node)
        return false;
    if (node->kind == ND_MEMBER && node->member && node->member->name &&
        node->member->name->len == 8 &&
        !strncmp(node->member->name->loc, "__opaque", 8) && node->lhs &&
        node->lhs->ty && type_layout_is_host_owned(ctx, node->lhs->ty, 0))
        return true;
    return stores_through_host_opaque(ctx, node->lhs) ||
           stores_through_host_opaque(ctx, node->rhs);
}

// Forward declaration
// serialize_expr's actual switch-on-node->kind body, renamed so the
// public serialize_expr can wrap it with the _BitInt width-mask check below
// without recursing into itself.
static void serialize_expr_raw(FILE *f, VirtualMachine *vm,
                               SerializeContext *ctx, Node *node,
                               int parent_prec);
// matches CCCC's own struct va_list structurally (defined
// further down, near its own long comment) -- forward-declared here so
// ND_FUNCALL (inside serialize_expr's own switch, above the definition
// textually) can call it too.
// does `var` belong to `fn`'s own locals list? Defined near
// serialize_nested_preamble() (with the rest of the nested-function-upvar
// machinery); forward-declared here so ND_BLOCK_LITERAL's capture-copy
// (serialize_expr, above that machinery in file order) can reuse it.
// defined near serialize_global_var (with the rest of the
// declaration-printing machinery); forward-declared here so the hoisted-local
// declarator (serialize_function, above that machinery in file order) can
// reuse it too.
// defined near the other include-provenance predicates (with
// global_is_header_supplied); forward-declared here so
// rename_colliding_static_names() (above that machinery in file order) can
// share the exact same "does this definition actually reach the output"
// test the emitter itself uses, instead of a hand-rolled paraphrase that can
// drift out of sync with it.
// mutually recursive with serialize_stmt -- see the comment on its
// definition, near ND_BLOCK below.

// Print an escaped string literal covering exactly `len` bytes of `str` --
// NOT NUL-terminated iteration.: a NUL-terminated for-loop (the
// previous implementation) truncates at the first embedded NUL, silently
// dropping any bytes after it (e.g. `char a[4] = {1,0,2,0};`, legal C with
// no string semantics at all). NUL bytes are always escaped as the 3-digit
// octal form `\000` (never the 1-digit `\0`) -- `\0` immediately followed
// by an ASCII digit in the emitted source (e.g. a NUL followed by the
// character '1') would be misparsed by the host compiler as a 2-digit
// octal escape `\01`; `\000` has no such ambiguity.
void serialize_string_n(FILE *f, const char *str, int len) {
    // A C string literal always gets an implicit trailing NUL from the host
    // compiler regardless of what's inside the quotes, so a `str`/`len` that
    // already ends in one (the common case: an ordinary string literal's
    // array_len includes its own terminator) doesn't need that last byte
    // spelled out explicitly -- the compiler adds an identical one right
    // back. Strip exactly one such trailing NUL, not more: any NUL before
    // it is genuine embedded content and must stay escaped, and the
    // resulting byte sequence is identical either way once the array
    // declaration's own size (set independently, from the same `len` this
    // caller had before calling in) still governs how many bytes actually
    // land in memory. This was previously spelled out unconditionally --
    // harmless for plain data, but a `\000` this close to the closing quote
    // of a printf-style format-string argument reads to clang's -Wformat
    // checker as a suspicious embedded NUL and fails a -Werror native
    // build (clang 18/Ubuntu, Linux aarch64 release CI) even though the
    // bytes were always correct.
    if (len > 0 && str[len - 1] == '\0')
        len--;
    fprintf(f, "\"");
    for (int i = 0; i < len; i++) {
        unsigned char c = (unsigned char)str[i];
        switch (c) {
            case '\n':
                fprintf(f, "\\n");
                break;
            case '\r':
                fprintf(f, "\\r");
                break;
            case '\t':
                fprintf(f, "\\t");
                break;
            case '\\':
                fprintf(f, "\\\\");
                break;
            case '"':
                fprintf(f, "\\\"");
                break;
            default:
                if (c >= 32 && c < 127)
                    fputc(c, f);
                else
                    fprintf(f, "\\%03o", c);
                break;
        }
    }
    fprintf(f, "\"");
}

// Prints a `u`/`U`/`L` string literal for `count` elements of `elem_size`
// bytes, dropping one trailing NUL element like serialize_string_n().
static void serialize_wide_string(FILE *f, const char *data, int elem_size,
                                  bool is_unsigned, int count) {
    if (count > 0) {
        unsigned long long last = 0;
        memcpy(&last, data + (size_t)(count - 1) * elem_size, elem_size);
        if (last == 0)
            count--;
    }
    fprintf(f, "%s\"", elem_size == 2 ? "u" : is_unsigned ? "U" : "L");
    bool after_hex = false;
    for (int i = 0; i < count; i++) {
        unsigned long long c = 0;
        memcpy(&c, data + (size_t)i * elem_size, elem_size);
        if (c >= 32 && c < 127) {
            if (after_hex && isxdigit((int)c))
                fprintf(f, "\" \"");
            if (c == '\\' || c == '"')
                fputc('\\', f);
            fputc((int)c, f);
            after_hex = false;
        } else {
            fprintf(f, "\\x%llX", c);
            after_hex = true;
        }
    }
    fprintf(f, "\"");
}

// index of `var` in `block_fn`'s capture list, or -1. Mirrors
// find_capture_index (codegen.c) exactly -- kept as an independent copy
// here rather than shared, since codegen's version is `static` in a
// different translation unit and this file's dependency surface is
// otherwise limited to internal.h's declarations.
int block_capture_index(Obj *block_fn, Obj *var) {
    if (!block_fn || !var)
        return -1;
    for (int i = 0; i < obj_blk(block_fn)->num_captures; i++)
        if (obj_blk(block_fn)->captures[i] == var)
            return i;
    return -1;
}

// the env struct name serialize_block_preamble paired with
// `block_fn`, or NULL if `block_fn` isn't a block function (or somehow has
// no entry -- defensive only, every Obj.is_block function gets one).
const char *find_block_env(SerializeContext *ctx, Obj *block_fn) {
    for (int i = 0; i < ctx->block_envs_len; i++)
        if (ctx->block_envs[i].block_fn == block_fn)
            return ctx->block_envs[i].env_struct_name;
    return NULL;
}

// Prints the capture of a runtime-sized array, which holds its address, as the
// array itself. Up to "->__cap", which the caller adds.
static void open_captured_vla(FILE *f, SerializeContext *ctx, Obj *var) {
    fprintf(f, "(*(");
    serialize_type_decl(f, ctx, pointer_to(ctx->vm, var->ty), "");
    fprintf(f, ")");
}

// when `var` is captured by the block literal currently being
// serialized (ctx->current_fn), print the descriptor-field access that
// reaches it through __static_link and return true; otherwise print
// nothing and return false so the caller falls back to the variable's
// plain name. Mirrors gen_addr's cap_idx >= 0 branch (codegen.c) exactly:
// a plain capture's descriptor field holds the snapshotted value directly,
// while an is_block_var capture's field holds the shared heap box's
// pointer, so reading the *value* needs one extra dereference -- the `->`
// in `(*((T*)p)->__capK)` already binds tighter than the outer `*`, so this
// is unambiguous without further parenthesization.
static bool serialize_block_capture_ref(FILE *f, SerializeContext *ctx,
                                        Obj *var) {
    if (!ctx->current_fn || !ctx->current_fn->is_block)
        return false;
    int idx = block_capture_index(ctx->current_fn, var);
    if (idx < 0)
        return false;
    const char *env = find_block_env(ctx, ctx->current_fn);
    if (!env)
        env = "struct __cccc_block_env_?"; // defensive only, see find_block_env
    if (var->is_block_var)
        fprintf(f, "(*((%s *)__static_link)->__cap%d)", env, idx);
    else if (var->ty->kind == TY_VLA) {
        open_captured_vla(f, ctx, var);
        fprintf(f, "((%s *)__static_link)->__cap%d)", env, idx);
    } else
        fprintf(f, "((%s *)__static_link)->__cap%d", env, idx);
    return true;
}

// the env struct name serialize_nested_preamble paired with
// `owner_fn`, or a defensive placeholder if somehow missing (every function
// that directly parents a nested function gets an entry -- see
// NestedEnvEntry's comment).
static const char *find_nested_env_name(SerializeContext *ctx, Obj *owner_fn) {
    for (int i = 0; i < ctx->nested_envs_len; i++)
        if (ctx->nested_envs[i].owner_fn == owner_fn)
            return ctx->nested_envs[i].env_struct_name;
    return "struct __cccc_nenv_?";
}

// builds a C expression, of type `<target>'s own env struct> *`,
// giving the address of `target`'s env struct instance as seen from inside
// `from_fn`'s own serialized body -- `from_fn` must be nested and `target`
// must be `from_fn`'s immediate parent or a stricter ancestor of it (never
// `from_fn` itself; callers already special-case that, since it just means
// "my own env", `&__cccc_nenv`, with nothing to chase).
//
// Mirrors codegen_expr.c's calling_nested static-link chase
// (:2938-2960) exactly: `from_fn`'s own `__static_link` parameter already
// *is* a pointer to its immediate parent's env (untyped `void *`, so it
// only needs a cast); reaching a stricter ancestor means walking that
// env's own `__up` field once per intervening level, casting at each hop.
static char *nested_env_ptr_expr(VirtualMachine *vm, SerializeContext *ctx,
                                 Obj *from_fn, Obj *target) {
    Obj  *p = obj_fn(from_fn)->parent_fn;
    char *expr =
        arena_format(vm, "((%s *)__static_link)", find_nested_env_name(ctx, p));
    while (p != target) {
        p    = obj_fn(p)->parent_fn;
        expr = arena_format(vm, "((%s *)%s->__up)",
                            find_nested_env_name(ctx, p), expr);
    }
    return expr;
}

// The hidden first argument of a call to the nested function `callee`.
void serialize_nested_env_arg(FILE *f, VirtualMachine *vm,
                              SerializeContext *ctx, Obj *callee) {
    Obj *callee_parent = obj_fn(callee)->parent_fn;
    Obj *current_fn    = ctx->current_fn;
    fprintf(f, "(void *)");
    if (callee_parent == current_fn)
        fprintf(f, "&__cccc_nenv");
    else if (current_fn && current_fn->is_nested &&
             !current_fn->is_block)
        fprintf(f, "%s",
                nested_env_ptr_expr(vm, ctx, current_fn,
                                    callee_parent));
    else
        // Unreachable in valid C (a nested function's name has
        // block scope, only visible inside its own parent's nest)
        // -- mirror codegen_expr.c's identical fallback rather than
        // emit nothing.
        fprintf(f, "&__cccc_nenv");
}

// builds a C expression, of type `<block_anc's own descriptor
// struct> *`, giving block_anc's real descriptor pointer as seen from
// inside from_fn's own serialized body. from_fn must be nested and
// block_anc one of its ancestors that is a genuine Apple block
// (Obj.is_block) not directly owning the variable being reached (see
// serialize_nested_upvar_ref()'s own climb). Reuses nested_env_ptr_expr's
// existing chase up to block_anc's own env struct -- populated exactly
// like any other nested function's env, purely to pass block_anc's own
// directly-owned locals/params to ITS OWN nested children (e.g. a nested
// function reading the block's own param, the already-correct single-hop
// case) -- and adds one more `.__up` hop: serialize_function's populator
// sets a nested function's own env's `.__up` field to its own
// `__static_link` verbatim (`fn->is_nested ? "__static_link" : "(void
// *)0"`), and block_anc's REAL `__static_link` IS its descriptor pointer
// (ND_BLOCK_CALL always passes the descriptor as its callee's A0/
// __static_link) -- so this single extra hop reaches it exactly, whatever
// its own env's `.__up` field looks like is irrelevant here.
static char *block_ancestor_desc_ptr_expr(VirtualMachine   *vm,
                                          SerializeContext *ctx, Obj *from_fn,
                                          Obj *block_anc) {
    const char *env = find_block_env(ctx, block_anc);
    if (!env)
        env = "struct __cccc_block_env_?"; // defensive only, see find_block_env
    return arena_format(vm, "((%s *)%s->__up)", env,
                        nested_env_ptr_expr(vm, ctx, from_fn, block_anc));
}

// Reads `var` through its `void *` field (see nested_upvar_is_untyped()).
static void serialize_untyped_upvar(FILE *f, VirtualMachine *vm,
                                    SerializeContext *ctx, Obj *var,
                                    const char *env_ptr, int idx) {
    fprintf(f, "(*(");
    serialize_type_decl(f, ctx, pointer_to(vm, var->ty), "");
    fprintf(f, ")%s->__uv%d)", env_ptr, idx);
}

// when `var` is an upvar of the nested function currently being
// serialized (ctx->current_fn) -- i.e. a local/param owned by one of its
// ancestors, recorded by serialize_nested_preamble()'s analysis pass --
// print the env-chase expression that reaches it and return true;
// otherwise print nothing and return false so the caller falls back to the
// variable's plain name (its own local/param, or a block capture, handled
// separately above). Every legal upvar reference was already validated
// (see serialize_nested_preamble()) by the time this ever runs.
static bool serialize_nested_upvar_ref(FILE *f, VirtualMachine *vm,
                                       SerializeContext *ctx, Obj *var) {
    // is_block reuses is_nested for VM codegen purposes (parse_blocks.c) --
    // a block's own outer-local reference is already fully handled by
    // serialize_block_capture_ref() above, a distinct, already-correct
    // mechanism; excluded here so it's never double-handled.
    if (!ctx->current_fn || !ctx->current_fn->is_nested ||
        ctx->current_fn->is_block)
        return false;
    for (Obj *v = obj_fn(ctx->current_fn)->locals; v; v = v->next)
        if (v == var)
            return false; // owned by the nested function itself, not an upvar
    Obj *owner       = NULL;
    Obj *block_owner = NULL;
    for (Obj *anc = obj_fn(ctx->current_fn)->parent_fn; anc;
         anc      = obj_fn(anc)->parent_fn) {
        bool is_own = false;
        for (Obj *v = obj_fn(anc)->locals; v; v = v->next)
            if (v == var) {
                is_own = true;
                break;
            }
        if (is_own) {
            owner = anc;
            break;
        }
        // `anc` doesn't own `var` directly -- if `anc` is a block,
        // it's a hard boundary (see record_nested_upvar()'s identical
        // climb): `var` is owned by one of THAT BLOCK's own ancestors, but
        // was already captured transitively into the block's own
        // descriptor at parse time, and must be read from there rather
        // than by continuing this climb toward the real, further-out
        // owner.
        if (anc->is_block) {
            block_owner = anc;
            break;
        }
    }
    if (block_owner) {
        int idx = block_capture_index(block_owner, var);
        if (idx < 0)
            return false; // defensive only -- record_nested_upvar() already
                          // validated this at parse-adjacent analysis time
        char *desc_ptr =
            block_ancestor_desc_ptr_expr(vm, ctx, ctx->current_fn, block_owner);
        // Mirrors serialize_block_capture_ref()'s identical is_block_var
        // arm: the descriptor's own capture slot holds the shared heap
        // box's pointer for a __block local, one extra dereference to
        // reach the value.
        if (var->is_block_var)
            fprintf(f, "(*%s->__cap%d)", desc_ptr, idx);
        else if (var->ty->kind == TY_VLA) {
            open_captured_vla(f, ctx, var);
            fprintf(f, "%s->__cap%d)", desc_ptr, idx);
        } else
            fprintf(f, "%s->__cap%d", desc_ptr, idx);
        return true;
    }
    if (!owner)
        return false; // defensive only -- see the identical scan below
    NestedEnvEntry *e = NULL;
    for (int i = 0; i < ctx->nested_envs_len; i++)
        if (ctx->nested_envs[i].owner_fn == owner) {
            e = &ctx->nested_envs[i];
            break;
        }
    if (!e)
        return false; // defensive only -- owner must already have an entry
    int idx = -1;
    for (int i = 0; i < e->upvars_len; i++)
        if (e->upvars[i] == var) {
            idx = i;
            break;
        }
    if (idx < 0)
        return false; // defensive only

    // a __block-storage upvar's field holds a T ** (address of the
    // shared heap-box pointer) -- one more dereference than an ordinary
    // upvar's T * to reach the actual value, mirroring
    // serialize_block_capture_ref()'s identical is_block_var arm.
    char *env_ptr = nested_env_ptr_expr(vm, ctx, ctx->current_fn, owner);
    if (var->is_block_var)
        fprintf(f, "(**%s->__uv%d)", env_ptr, idx);
    else if (nested_upvar_is_untyped(var))
        serialize_untyped_upvar(f, vm, ctx, var, env_ptr, idx);
    else
        fprintf(f, "(*%s->__uv%d)", env_ptr, idx);
    return true;
}

// True when an ND_ALOAD/ND_ASTORE address expression has a pointee the
// __atomic_*_n builtins accept.
// Whether a packed struct on the way to `addr` may misalign what it points to.
// A pointer loaded from memory is taken to be aligned. `object` says that
// `addr` names the object itself, not a pointer to it.
static bool is_misaligned(Node *addr, bool object) {
    for (; addr; addr = addr->lhs) {
        bool names_object = object || (addr->ty && addr->ty->kind == TY_ARRAY);
        switch (addr->kind) {
            case ND_ADDR:
                object = true;
                break;
            case ND_DEREF:
                if (!names_object)
                    return false;
                object = false;
                break;
            case ND_MEMBER: {
                Member *m = addr->member;
                if (!names_object)
                    return false;
                if (!m || !addr->lhs || !addr->lhs->ty ||
                    addr->lhs->ty->align < m->ty->align ||
                    m->offset % m->ty->align != 0)
                    return true;
                object = true;
                break;
            }
            case ND_CAST:
            case ND_ADD:
            case ND_SUB:
                break;
            case ND_VAR:
                return !object && addr->var->holds_misaligned;
            default:
                return false;
        }
    }
    return false;
}

static bool is_misaligned_address(Node *addr) {
    return is_misaligned(addr, false);
}

// Older clang releases take the address given to an __atomic_*_n or fetch
// builtin to be aligned, so a misaligned one goes to the generic builtins.
bool atomic_serializable_pointee(Node *addr) {
    return addr && addr->ty && addr->ty->base &&
           atomic_in_register(addr->ty->base) && !is_misaligned_address(addr);
}

// The host builtin a fetch-and-op node lowers to, or NULL when its operand is
// one a host compiler rejects (_Bool, float, _BitInt, 16 bytes, and and/or/xor
// on a pointer): those keep the CAS loop. Fills the address, value and the
// byte multiplier a scaled pointer op needs.
static const char *atomic_fetch_builtin(VirtualMachine *vm, Node *n, Node **obj,
                                        Node **val, long long *scale) {
    if (!n->atomic_fetch_op || !n->body || !n->body->next)
        return NULL;
    *obj = n->body->lhs->rhs;
    *val = n->body->next->lhs->rhs;
    if (!(*obj)->ty || (*obj)->ty->kind != TY_PTR || !(*obj)->ty->base)
        return NULL;
    if (is_misaligned_address(*obj))
        return NULL;
    Type *pt     = (*obj)->ty->base;
    *scale       = 1;
    bool add_sub = n->atomic_fetch_op == ND_ADD || n->atomic_fetch_op == ND_SUB;
    if (pt->kind == TY_PTR) {
        if (!add_sub)
            return NULL;
        if (n->atomic_fetch_scaled) {
            if (!pt->base || pt->base->kind == TY_VLA || pt->base->size <= 0)
                return NULL;
            *scale = pt->base->size;
        }
    } else if (pt->kind == TY_BOOL || pt->kind == TY_BITINT || is_flonum(pt) ||
               !is_integer(pt) ||
               (pt->size != 1 && pt->size != 2 && pt->size != 4 &&
                pt->size != 8)) {
        return NULL;
    }
    switch (n->atomic_fetch_op) {
        case ND_ADD:
            return n->atomic_fetch_old ? "__atomic_fetch_add"
                                       : "__atomic_add_fetch";
        case ND_SUB:
            return n->atomic_fetch_old ? "__atomic_fetch_sub"
                                       : "__atomic_sub_fetch";
        case ND_BITAND:
            return n->atomic_fetch_old ? "__atomic_fetch_and"
                                       : "__atomic_and_fetch";
        case ND_BITOR:
            return n->atomic_fetch_old ? "__atomic_fetch_or"
                                       : "__atomic_or_fetch";
        case ND_BITXOR:
            return n->atomic_fetch_old ? "__atomic_fetch_xor"
                                       : "__atomic_xor_fetch";
        default:
            return NULL;
    }
}

// cccc's memory_order enum (include/stdatomic.h) is declared in the
// same relaxed/consume/acquire/release/acq_rel/seq_cst order as glibc's, so
// its values already coincide with GCC/Clang's __ATOMIC_* numbering -- but
// that coincidence is only used here to pick a *name* for readability, never
// relied on to skip emitting the value: an out-of-range constant falls
// through to the raw-integer arm below rather than being clamped or asserted.
static const char *atomic_order_name(long long order) {
    switch (order) {
        case 0:
            return "__ATOMIC_RELAXED";
        case 1:
            return "__ATOMIC_CONSUME";
        case 2:
            return "__ATOMIC_ACQUIRE";
        case 3:
            return "__ATOMIC_RELEASE";
        case 4:
            return "__ATOMIC_ACQ_REL";
        case 5:
            return "__ATOMIC_SEQ_CST";
        default:
            return NULL;
    }
}

// A load takes no release half and a store no acquire half; the builtins would
// otherwise warn and fall back to seq_cst themselves.
const char *atomic_mo_name(uint8_t mo, int kind) {
    long long order = mo ? mo - 1 : 5;
    if (kind == 0 && (order == 3 || order == 4))
        order = 5;
    if (kind == 1 && (order == 1 || order == 2 || order == 4))
        order = 5;
    return atomic_order_name(order);
}

void atomic_cas_mo_names(Node *cas, const char **succ, const char **fail) {
    long long s = cas->atomic_mo ? cas->atomic_mo - 1 : 5;
    long long f = cas->atomic_mo_fail ? cas->atomic_mo_fail - 1 : 5;
    if (f == 3 || f == 4)
        f = 5;
    if (f == 5)
        s = 5;
    else if (f == 2 || f == 1)
        s = s == 0 || s == 1 ? 2 : s == 3 ? 4 : s;
    *succ = atomic_order_name(s);
    *fail = atomic_order_name(f);
}

// an address operand handed to a __atomic_* builtin must not carry
// the _Atomic qualifier in its static type -- clang rejects
// `__atomic_store_n(&x, ...)` outright when x is spelled through a host
// atomic typedef ("address argument to atomic operation must be a pointer
// to integer or pointer ('atomic_int *' (aka '_Atomic(int) *') invalid)"),
// because declarations print through those typedef names (atomic_int -> the
// real <stdatomic.h> _Atomic int) and so &x has type _Atomic(int)*. The
// builtins' own contract wants a pointer to the *unqualified* pointee --
// atomicity lives in the object, not the argument's spelling, exactly as
// the hand-written __cccc_ensure_mtx/__cccc_ensure_cnd shims below already
// assume when they cast once_flag/mtx->__handle for their own __atomic_*
// calls. So when the operand is a pointer to an _Atomic-qualified pointee,
// emit a cast to that pointee with the qualifier stripped: a shallow copy
// of the pointee Type with origin severed, so find_typedef_name_exact
// cannot re-spell the atomic typedef by identity and the canonical spelling
// ("int", "long", "_Bool", "void *"...) falls out instead. Anything else
// serializes byte-identical to before.
// A pointee whose qualifiers were stripped (`typeof` of a comma operand) still
// spells as its atomic typedef, so the host would see the _Atomic type again.
static bool pointee_spelled_atomic(SerializeContext *ctx, Type *base) {
    if (base->is_atomic)
        return true;
    TypeName *name = find_typedef_name_exact(ctx, base);
    return name && name->ty && name->ty->is_atomic;
}

// <stdatomic.h> casts every address to the unqualified pointee, and the fetch
// lowering casts it again; such casts only re-spell the type, so they are
// dropped before the one emitted below.
static Node *peel_atomic_respell_cast(Node *addr) {
    while (addr && addr->kind == ND_CAST && addr->lhs && addr->ty &&
           addr->ty->kind == TY_PTR && addr->ty->base && addr->lhs->ty &&
           addr->lhs->ty->kind == TY_PTR && addr->lhs->ty->base) {
        Type *to = addr->ty->base, *from = addr->lhs->ty->base;
        if (to->kind != from->kind || to->size != atomic_value(from)->size ||
            to->is_unsigned != from->is_unsigned ||
            to->is_const != from->is_const ||
            to->is_volatile != from->is_volatile)
            break;
        addr = addr->lhs;
    }
    return addr;
}

// Host compilers call libatomic for an atomic object of any other size.
void note_wide_atomic(VirtualMachine *vm, Type *ty) {
    if (ty->size != 1 && ty->size != 2 && ty->size != 4 && ty->size != 8)
        vm->compiler.wide_atomics = true;
}

// A copy of `ty` to requalify and print, which no typedef name matches.
static Type *respelled_type(VirtualMachine *vm, Type *ty) {
    Type *copy   = copy_type(vm, ty);
    copy->origin = NULL;
    return copy;
}

// Atomic access for the types the host's __atomic_*_n builtins do not take. An
// object declared _Atomic is read and assigned plainly, which is seq_cst. Any
// other keeps its own size and alignment, which an _Atomic lvalue would not.
static Node *declared_atomic(VirtualMachine *vm, Node *addr) {
    if (is_misaligned_address(addr))
        return NULL;
    Node *declared = peel_atomic_respell_cast(addr);
    Type *base     = declared->ty->base;
    return base->is_atomic && is_compatible(unqualified(vm, base),
                                            unqualified(vm, addr->ty->base))
               ? declared
               : NULL;
}

// Prints an atomic operation's address, after its name and size when the
// address may be misaligned.
static void serialize_atomic_call(FILE *f, VirtualMachine *vm,
                                  SerializeContext *ctx, const char *op,
                                  const char *builtin, Node *addr) {
    if (declared_atomic(vm, addr))
        note_wide_atomic(vm, addr->ty->base);
    else
        vm->compiler.wide_atomics = true;
    if (ctx->atomic_library && is_misaligned_address(addr)) {
        fprintf(f, "__cccc_atomic_%s(sizeof(__cccc_atomic_v), (void *)(", op);
        serialize_expr(f, vm, ctx, addr, 0);
    } else {
        // Parentheses keep the commas of a compound literal out of a macro's.
        fprintf(f, "%s((", builtin);
        serialize_expr(f, vm, ctx, addr, 0);
    }
    fprintf(f, ")");
}

static void serialize_atomic_temp(FILE *f, VirtualMachine *vm,
                                  SerializeContext *ctx, Type *obj) {
    fprintf(f, "__extension__ ({ ");
    serialize_type_decl(f, ctx, unqualified(vm, obj), "__cccc_atomic_v");
}

void serialize_atomic_object_load(FILE *f, VirtualMachine *vm,
                                  SerializeContext *ctx, Node *node) {
    Node *declared = declared_atomic(vm, node->lhs);
    if (declared) {
        note_wide_atomic(vm, declared->ty->base);
        fprintf(f, "(*(");
        serialize_expr(f, vm, ctx, declared, 0);
        fprintf(f, "))");
        return;
    }
    serialize_atomic_temp(f, vm, ctx, node->lhs->ty->base);
    fprintf(f, "; ");
    serialize_atomic_call(f, vm, ctx, "load", "__atomic_load", node->lhs);
    fprintf(f, ", &__cccc_atomic_v, %s); __cccc_atomic_v; })",
            atomic_mo_name(node->atomic_mo, 0));
}

void serialize_atomic_object_store(FILE *f, VirtualMachine *vm,
                                   SerializeContext *ctx, Node *node) {
    Node *declared = declared_atomic(vm, node->lhs);
    if (declared) {
        note_wide_atomic(vm, declared->ty->base);
        fprintf(f, "(*(");
        serialize_expr(f, vm, ctx, declared, 0);
        fprintf(f, ") = ");
        serialize_expr(f, vm, ctx, node->rhs, 2);
        fprintf(f, ")");
        return;
    }
    serialize_atomic_temp(f, vm, ctx, node->lhs->ty->base);
    fprintf(f, " = ");
    serialize_expr(f, vm, ctx, node->rhs, 2);
    fprintf(f, "; ");
    serialize_atomic_call(f, vm, ctx, "store", "__atomic_store", node->lhs);
    fprintf(f, ", &__cccc_atomic_v, %s); __cccc_atomic_v; })",
            atomic_mo_name(node->atomic_mo, 1));
}

static void serialize_atomic_object_exchange(FILE *f, VirtualMachine *vm,
                                             SerializeContext *ctx,
                                             Node *node) {
    Node *declared = declared_atomic(vm, node->lhs);
    serialize_atomic_temp(f, vm, ctx, node->lhs->ty->base);
    fprintf(f, " = ");
    serialize_expr(f, vm, ctx, node->rhs, 2);
    fprintf(f, ", __cccc_atomic_o; ");
    serialize_atomic_call(
        f, vm, ctx, "exchange",
        declared ? "__CCCC_ATOMIC_EXCHANGE" : "__atomic_exchange",
        declared ? declared : node->lhs);
    fprintf(f, ", &__cccc_atomic_v, &__cccc_atomic_o, %s); __cccc_atomic_o; })",
            atomic_mo_name(node->atomic_mo, 2));
}

static void serialize_atomic_object_cas(FILE *f, VirtualMachine *vm,
                                        SerializeContext *ctx, Node *node) {
    const NodeAtom *atom     = node_atom(node);
    Node           *declared = declared_atomic(vm, atom->cas_addr);
    Type           *obj      = atom->cas_addr->ty->base;
    const char     *succ, *fail;
    atomic_cas_mo_names(node, &succ, &fail);
    serialize_atomic_temp(f, vm, ctx, obj);
    fprintf(f, " = ");
    serialize_expr(f, vm, ctx, atom->cas_new, 2);
    fprintf(f, "; ");
    serialize_atomic_call(f, vm, ctx, "compare_exchange",
                          declared                  ? "__CCCC_ATOMIC_CAS"
                          : atomic_in_register(obj) ? "__atomic_compare_exchange"
                                                    : "__CCCC_ATOMIC_CAS_PLAIN",
                          declared ? declared : atom->cas_addr);
    fprintf(f, ", ((__typeof__(__cccc_atomic_v) *)");
    serialize_expr(f, vm, ctx, atom->cas_old, get_precedence(ND_CAST));
    fprintf(f, "), &__cccc_atomic_v, ");
    if (!ctx->atomic_library || !is_misaligned_address(atom->cas_addr))
        fprintf(f, "%d, ", node->atomic_weak ? 1 : 0);
    fprintf(f, "%s, %s); })", succ, fail);
}

// ---- Misaligned atomics ----
//
// The host compilers may use instructions that fault on a misaligned address,
// and clang takes the address of a builtin to be aligned. The library functions
// behind the builtins take any address, so those are called by name.

typedef struct {
    VirtualMachine *vm;
    NodeSet         targets; // named for their address, not their value
    bool            found, changed;
} MisalignedWalk;

static bool is_misaligned_atomic(Node *n) {
    return n && (n->kind == ND_MEMBER || n->kind == ND_DEREF) && n->ty &&
           n->ty->is_atomic && is_misaligned(n, true);
}

static void find_misaligned(Node *n, void *walk) {
    MisalignedWalk *w = walk;
    switch (n->kind) {
        case ND_ASSIGN:
            // The address a read-modify-write loop keeps in a temporary.
            if (n->lhs->kind == ND_VAR && n->lhs->ty->kind == TY_PTR &&
                !n->lhs->var->name[0] && !n->lhs->var->holds_misaligned &&
                is_misaligned_address(n->rhs))
                n->lhs->var->holds_misaligned = w->changed = true;
            // fallthrough
        case ND_ADDR:
            node_set_add(&w->targets, n->lhs);
            break;
        case ND_ASM:
            for (Node *a = n->args; a; a = a->next)
                node_set_add(&w->targets, a);
            break;
        case ND_ALOAD:
        case ND_ASTORE:
        case ND_EXCH:
            w->found |= is_misaligned_address(n->lhs);
            break;
        case ND_CAS:
            w->found |= is_misaligned_address(node_atom(n)->cas_addr);
            break;
        default:
            break;
    }
    w->found |= is_misaligned_atomic(n);
}

// Spells a plain read or assignment as the operation it stands for.
static void name_misaligned(Node *n, void *walk) {
    MisalignedWalk *w  = walk;
    VirtualMachine *vm = w->vm;
    if (n->kind == ND_ASSIGN && is_misaligned_atomic(n->lhs)) {
        n->kind = ND_ASTORE;
        n->lhs  = new_unary(vm, ND_ADDR, n->lhs, n->tok);
        n->lhs->ty = pointer_to(vm, n->lhs->lhs->ty);
    } else if (is_misaligned_atomic(n) && node_set_add(&w->targets, n)) {
        Node *object = new_node(vm, n->kind, n->tok);
        *object      = *n;
        object->next = NULL;
        node_set_add(&w->targets, object);
        n->kind    = ND_ALOAD;
        n->rhs     = NULL;
        n->lhs     = new_unary(vm, ND_ADDR, object, n->tok);
        n->lhs->ty = pointer_to(vm, object->ty);
    }
}

void serialize_misaligned_atomics(FILE *f, VirtualMachine *vm,
                                  SerializeContext *ctx, Obj *fn) {
    if (!obj_fn(fn)->body || vm->compiler.emit_cbmc)
        return;
    MisalignedWalk walk = {.vm = vm};
    do {
        walk.changed = false;
        serialize_ast_walk(obj_fn(fn)->body, find_misaligned, &walk);
    } while (walk.changed);
    if (walk.found) {
        serialize_ast_walk(obj_fn(fn)->body, name_misaligned, &walk);
        if (!ctx->atomic_library)
            fprintf(f, "%s\n", CCCC_SHIM_atomic_library);
        ctx->atomic_library = true;
    }
    free(walk.targets.slots);
}

// Whether `addr` goes through `(T *)((char *)ptr + off)`.
static bool is_offset_address(Node *addr) {
    while (addr && (addr->kind == ND_ADDR || addr->kind == ND_DEREF ||
                    addr->kind == ND_CAST || addr->kind == ND_MEMBER))
        addr = addr->lhs;
    return addr && (addr->kind == ND_ADD || addr->kind == ND_SUB);
}

void serialize_atomic_addr(FILE *f, VirtualMachine *vm, SerializeContext *ctx,
                           Node *addr) {
    addr = peel_atomic_respell_cast(addr);
    if (!addr || !addr->ty || addr->ty->kind != TY_PTR || !addr->ty->base ||
        (!pointee_spelled_atomic(ctx, addr->ty->base) &&
         !is_offset_address(addr))) {
        serialize_expr(f, vm, ctx, addr, 2);
        return;
    }
    Type *pointee = respelled_type(vm, addr->ty->base);
    clear_atomic(pointee);
    fprintf(f, "(");
    serialize_type(f, ctx, pointee);
    fprintf(f, " *)");
    if (is_offset_address(addr))
        fprintf(f, "(void *)"); // hides the char * from clang
    // Same comma-guarded argument position the bare operand occupied
    // before ((b)).
    serialize_expr(f, vm, ctx, addr, 2);
}

// C's default argument promotions (C17 6.5.2.2p6/7,
// applied to a variadic call's own trailing arguments) mean a real
// `va_arg(ap, T)` may never spell a promotable T -- clang/gcc both
// diagnose it explicitly ("second argument to 'va_arg' is of promotable
// type 'float'/'char'/...; this va_arg has undefined behavior because
// arguments will be promoted to 'double'/'int'"). CCCC's own VM-ABI
// va_arg macro reads exactly `type`'s own width from the slot (its
// __builtin_choose_expr's fp arm already special-cases float, but only to
// pick the 8-byte double-read path -- the *printed* type argument still
// came from the user's literal `type` text, unpromoted) and happens to
// work regardless, since the VM's own calling convention always writes a
// full 8-byte slot -- so this had no VM-visible symptom, only a native
// diagnostic (confirmed against real clang: unpromoted `char`/`float`
// both actually round-trip correctly here since clang's promotion and
// CCCC's slot width agree, but printing the promoted type is what a real
// host compiler's own <stdarg.h> expects and is the only way to silence
// the UB warning). Mirrors integer_promotion (type.c, static) for the
// integer half; float is the one additional case that helper doesn't
// cover, since it's scoped to is_integer().
static Type *va_arg_promoted_type(Type *ty) {
    if (!ty)
        return ty;
    if (ty->kind == TY_FLOAT)
        return ty_double;
    if (is_integer(ty) && ty->kind != TY_BITINT && ty->size < 4)
        return ty_int;
    return ty;
}

// Parameter type an unprototyped call passes `ty` as: the default argument
// promotions, with arrays and functions decayed to pointers.
static Type *unprototyped_arg_type(VirtualMachine *vm, Type *ty) {
    if (ty && !ty->is_vector && (ty->kind == TY_ARRAY || ty->kind == TY_VLA))
        return pointer_to(vm, ty->base);
    if (ty && ty->kind == TY_FUNC)
        return pointer_to(vm, ty);
    return va_arg_promoted_type(ty);
}

// A call made through an unprototyped declaration whose arguments disagree
// with the prototype the output declares the function with: the host compiler
// would reject it, so the callee is cast to the call's own argument types.
static bool unprototyped_call_mismatch(VirtualMachine *vm, Node *call) {
    Node *callee = call->lhs;
    if (!call->func_ty || !call->func_ty->is_unprototyped || !callee ||
        callee->kind != ND_VAR || !callee->var || !callee->var->is_function ||
        callee->var->is_nested || callee->var->is_block)
        return false;
    Type *decl = callee->var->ty;
    if (!decl || decl->kind != TY_FUNC || decl->is_unprototyped)
        return false;
    Node *arg = call->args;
    Type *p   = decl->params;
    for (; arg && p; arg = arg->next, p = p->next) {
        Type *want = decl->is_knr_def ? va_arg_promoted_type(p) : p;
        if (!is_compatible(unprototyped_arg_type(vm, arg->ty), want))
            return true;
    }
    return p || (arg && !decl->is_variadic);
}

// the rightmost operand of a comma chain, drilling through nested
// ND_COMMA nodes (an initializer's balanced-comma tree nests both ways, but
// the compound literal's hidden temp always sits on the right spine).
static Node *comma_chain_tail(Node *node) {
    while (node && node->kind == ND_COMMA && node->rhs)
        node = node->rhs;
    return node;
}

// is this chain's tail something whose address C allows taking? A
// plain variable, a member access, or a dereference -- exactly the lvalue
// shapes a lowered expression can end in. Anything else (a number, a binary
// result, another rvalue) falls back to the generic spelling.
static bool addr_comma_tail_is_lvalue(Node *chain) {
    Node *tail = comma_chain_tail(chain);
    return tail && node_is_lvalue(tail, 0);
}

// followup: drill through a postfix lvalue shell -- member accesses,
// plus the explicit ND_DEREF that `->` lowers to -- down to whatever sits
// at its base (`&((struct P){30, 12}).x` is ADDR(MEMBER(COMMA))). Returns
// that base only when it is a comma chain; NULL otherwise, leaving every
// other shape to the generic spelling.
static Node *addr_comma_base(Node *shell) {
    Node *n = shell;
    while (n && (n->kind == ND_MEMBER || n->kind == ND_DEREF))
        n = n->lhs;
    return n && n->kind == ND_COMMA ? n : NULL;
}

static bool opaque_member_access(Node *node);

// followup: spell a MEMBER/DEREF shell exactly as serialize_expr
// would, except that the comma chain at its bottom -- already emitted
// earlier in the surrounding `(chain..., ...)` sequence -- is replaced by
// the bare tail operand. This is what lets the & bind *inside* the chain
// while still covering every `.member`/`*` step above it:
// `&(memset(...) , t, t).x` re-spells as `(memset(...) , &t.x)`. Precedence
// bookkeeping mirrors serialize_expr's own (MEMBER 15 / DEREF 14), so a
// deref under a member access keeps its parentheses -- `->` lowers to
// MEMBER(DEREF(base)), which must come out `(*t).m`, not `*t.m`.
static Node *shell_reroot(Node *n, Node *base, Node *tail, Node *copies,
                          int *used) {
    if (n == base)
        return tail;
    Node *c = &copies[(*used)++];
    *c      = *n;
    c->lhs  = shell_reroot(n->lhs, base, tail, copies, used);
    return c;
}

static void serialize_addr_shell(FILE *f, VirtualMachine *vm,
                                 SerializeContext *ctx, Node *n, Node *base,
                                 Node *tail, int parent_prec) {
    if (!n || n == base) {
        serialize_expr(f, vm, ctx, n == base ? tail : n, parent_prec);
        return;
    }
    int  node_prec   = get_precedence(n->kind);
    bool need_parens = node_prec < parent_prec;
    if (need_parens)
        fprintf(f, "(");
    if (n->kind == ND_MEMBER) {
        if (opaque_member_access(n)) {
            // The member has no name to spell: re-root the shell on the
            // chain's tail and let the offset-based access print the lvalue.
            int depth = 0;
            for (Node *p = n; p != base; p = p->lhs)
                depth++;
            Node copies[depth];
            int  used = 0;
            serialize_expr(f, vm, ctx,
                           shell_reroot(n, base, tail, copies, &used),
                           parent_prec);
            for (int i = 0; i < used; i++)
                seq_forget(ctx, &copies[i]);
            if (need_parens)
                fprintf(f, ")");
            return;
        }
        serialize_addr_shell(f, vm, ctx, n->lhs, base, tail, node_prec);
        if (n->member && n->member->name)
            fprintf(f, ".%.*s", n->member->name->len, n->member->name->loc);
        else if (!n->member)
            // Same unresolved-member placeholder ND_MEMBER itself emits.
            fprintf(f, "./* unknown */");
        // else: an anonymous struct/union member -- transparent in C, no
        // spelling of its own (see ND_MEMBER's case for both).
    } else { // ND_DEREF -- the only other kind addr_comma_base() accepts
        fprintf(f, "*");
        serialize_addr_shell(f, vm, ctx, n->lhs, base, tail, node_prec);
    }
    if (need_parens)
        fprintf(f, ")");
}

// serialize `&(A, B, x)` as `(A, B, &x)` -- see the ND_ADDR case in
// serialize_expr(). Flattens nested comma levels into one parenthesized
// sequence (the comma operator is associative, so grouping is free --
// balanced_comma() in parse_init.c relies on the same fact), binds the &
// to the rightmost operand, and leaves every other operand to the ordinary
// serializer. `end` is the pre-computed rightmost operand -- compared by
// pointer identity so the &, and only the &, lands there: an initializer's
// balanced-comma tree terminates on *both* sides, and spelling `&` at the
// first non-comma child would bind it to a mid-chain assignment instead.
// followup: `wrap` is the addressed expression *above* the chain's
// tail -- a MEMBER/DEREF shell such as `.x` from `&((struct P){30, 12}).x`
// -- spelled by serialize_addr_shell() with the chain itself elided. The
// caller emits the enclosing parentheses unconditionally: a bare comma
// chain must never leak into a context that saw `&(...)`'s precedence
// (e.g. `p = &(cl)` would otherwise re-parse as `(p = a), b`).
// follow-up (not this ticket's scope, not reachable from either of
// its repros): the `" , "` at the bottom of this function is printed
// unconditionally -- if comma->lhs or comma->rhs ever resolves to a
// noop (ND_NULL_EXPR), this would print an empty operand too. The
// is_noop_expr guards at the recursive call above and at this function's
// own call site only cover comma->lhs's *immediate* children, not
// comma->rhs after it flattens through another ND_COMMA. Left as-is here;
// track any real repro as its own ticket rather than widening.
static void serialize_addr_comma(FILE *f, VirtualMachine *vm,
                                 SerializeContext *ctx, Node *comma, Node *end,
                                 Node *wrap) {
    // Left side: flatten nested comma chains into the same sequence. The
    // tail can only sit on the right spine, so lhs never gets the &.
    if (comma->lhs && comma->lhs->kind == ND_COMMA &&
        !is_noop_expr(comma->lhs->lhs) && !is_noop_expr(comma->lhs->rhs))
        serialize_addr_comma(f, vm, ctx, comma->lhs, NULL, NULL);
    else
        // Argument-separator precedence (2), same guard ND_FUNCALL's
        // argument loop uses ((b)) -- keeps a top-level `=` or `,`
        // inside the chain from leaking.
        serialize_expr(f, vm, ctx, comma->lhs, 2);
    fprintf(f, " , ");
    if (comma->rhs == end) {
        fprintf(f, "&");
        serialize_addr_shell(f, vm, ctx, wrap, comma, end,
                             get_precedence(ND_ADDR) + 1);
    } else if (comma->rhs && comma->rhs->kind == ND_COMMA) {
        serialize_addr_comma(f, vm, ctx, comma->rhs, end, wrap);
    } else {
        // A flattened left branch's own last element: plain spelling.
        serialize_expr(f, vm, ctx, comma->rhs, 2);
    }
}

// The leading `(T *)` of `((T *)((char *)ptr + off))`, without the pointee's
// `const`: clang rejects the stores of an aggregate initializer through a const
// lvalue, though hoist_mutable_type() has already made the object mutable.
// `volatile` and `_Atomic` decide how the element is accessed, so they stay.
// The origin is cut so that find_typedef_name_exact() cannot spell a const
// typedef again.
static void serialize_offset_cast_type(FILE *f, VirtualMachine *vm,
                                       SerializeContext *ctx, Type *ty,
                                       Node *ptr_operand) {
    // A pointer to an anonymous aggregate with no tag or typedef name would
    // print a fresh inline `struct { ... }`, which the host treats as a
    // different type from the declaration it came from. Name it through the
    // operand's own type instead (`__typeof__` does not evaluate it).
    if (ty && ty->kind == TY_PTR && ptr_operand && ptr_operand->ty &&
        ptr_operand->ty->kind == TY_PTR && type_needs_anon_aggregate(ctx, ty)) {
        fprintf(f, "(__typeof__(");
        serialize_expr(f, vm, ctx, ptr_operand, 0);
        fprintf(f, "))");
        if (ty->base->is_atomic)
            fprintf(f, "(void *)"); // hides the char * from clang
        return;
    }
    bool is_array = ty && (ty->kind == TY_ARRAY || ty->kind == TY_VLA);
    bool to_const = ty && ty->base && ty->base->is_const;
    fprintf(f, "(");
    if (!to_const && !is_array) {
        serialize_type(f, ctx, ty);
    } else {
        // Re-spell a plain pointer TO the element through serialize_type()
        // rather than printing `pointee *` by hand -- the pointee may itself
        // be a pointer or an array (an array of const-qualified function
        // pointers, e.g. `static int (*const table[])(void)`, or a row of a
        // 2-D array), where naive concatenation produces the unparseable
        // `(int (*)(void) *)` / `int [2] *` instead of `int (*)[2]`.
        Type *base = ty->base;
        if (to_const) {
            base           = respelled_type(vm, base);
            base->is_const = false;
        }
        serialize_type(f, ctx, pointer_to(vm, base));
    }
    fprintf(f, ")");
    if (ty && ty->base && ty->base->is_atomic)
        fprintf(f, "(void *)");
}

// Print indentation
void print_indent_level(FILE *f, int indent) {
    for (int i = 0; i < indent; i++)
        fprintf(f, "    ");
}

// --------: multi-word _BitInt(N>128) expression lowering ----------
//
// A _BitInt wider than 128 bits has no host scalar container (serialize_type
// spells 65..128 as __int128, but nothing exists past that) -- it lowers to
// an emitted `__cccc_bi<K>` struct (K = size/8 64-bit words,
// serialize_wide_bitint_preamble, src/core/serialize_shims.c) and every
// operation on it routes through src/stdlib/wide_bitint.c's runtime, extracted
// verbatim into this TU by the same preamble. This section is the
// expression-level half: it whitelists exactly the node kinds
// src/core/codegen_expr.c's own wide-_BitInt arms implement (that switch is the
// VM's authoritative enumeration -- it hard-errors on anything it doesn't
// handle, so mirroring it here is provably complete) and prints nothing
// (returning false) for every other node, so the ordinary switch below is
// unaffected for the overwhelming majority of expressions.

// True iff `ty` needs the __cccc_biK lowering -- i.e. has no host scalar/
// __int128 container. size<=16 (bit_width<=128) already round-trips through
// an ordinary integer or __int128 and every C operator works on it directly;
// only size>16 needs anything in this section.
static bool ty_is_super_wide_bitint(Type *ty) {
    return ty && ty->kind == TY_BITINT && ty->size > 16;
}

void serialize_value_expr(FILE *f, VirtualMachine *vm, SerializeContext *ctx,
                          Node *node, int prec) {
    Node *src = node;
    if (src && src->kind == ND_CAST && src->lhs)
        src = src->lhs; // same-type cast around the global
    bool realized =
        src && src->kind == ND_VAR && src->var && src->ty &&
        (src->ty->kind == TY_STRUCT || src->ty->kind == TY_UNION) &&
        node->ty && node->ty->kind == src->ty->kind &&
        src->var->ty != src->ty;
    if (!realized) {
        serialize_expr(f, vm, ctx, node, prec);
        return;
    }
    node = src;
    fprintf(f, "__extension__ ({ ");
    serialize_type(f, ctx, node->ty);
    fprintf(f, " __cccc_flex_t; __builtin_memcpy(&__cccc_flex_t, &");
    serialize_expr(f, vm, ctx, node, 15);
    fprintf(f, ", sizeof __cccc_flex_t); __cccc_flex_t; })");
}

// wraps a wide-_BitInt-typed `node` with __cccc_bitint_nonzero
// wherever C expects a scalar truth value (if/while/for conditions, `!`,
// `&&`/`||` operands, a `?:` condition) -- a raw __cccc_biK struct value
// cannot appear directly in any of those. Prints nothing and returns false
// when `node` isn't wide (the overwhelming common case); callers fall back
// to their own ordinary serialize_expr() call unchanged.
bool serialize_wide_bitint_truth(FILE *f, VirtualMachine *vm,
                                 SerializeContext *ctx, Node *node) {
    if (!node || !ty_is_super_wide_bitint(node->ty))
        return false;
    int words = node->ty->size / 8;
    int seq   = ctx->wide_bitint_seq++;
    fprintf(f, "({ __cccc_bi%d __cccc_bi_t%d = (", words, seq);
    serialize_expr(f, vm, ctx, node, 0);
    fprintf(f, "); __cccc_bitint_nonzero(__cccc_bi_t%d.w, %d); })", seq, words);
    return true;
}

// The int/narrow-BitInt/__int128 -> wide cast arm and the wide -> same range
// cast arm both need a source value bridged into a 2-word buffer at a known
// 128-bit width, since __cccc_bitint_extend (like every helper here) only
// ever reads a words/width-described buffer, never a scalar. `sign_spell` is
// "" for an unsigned source (zero-extend to 128 bits) or "unsigned " for a
// signed one -- wait, backwards: C's own (T) conversion sign/zero-extends
// per the *source*'s signedness when narrowing is not in play, so casting to
// `(is_signed ? "" : "unsigned ") __int128` performs the correct 128-bit
// widening before this function ever runs; see its call sites.
static void serialize_wide_bitint_int_bridge(FILE *f, VirtualMachine *vm,
                                             SerializeContext *ctx,
                                             Node *src_node, bool src_signed,
                                             int seq) {
    fprintf(f, "unsigned __int128 __cccc_bi_s%d = (unsigned __int128)(%s)(",
            seq, src_signed ? "__int128" : "unsigned __int128");
    serialize_expr(f, vm, ctx, src_node, 0);
    fprintf(f,
            "); uint64_t __cccc_bi_sw%d[2] = { "
            "(unsigned long long)__cccc_bi_s%d, "
            "(unsigned long long)(__cccc_bi_s%d >> 64) };",
            seq, seq, seq);
}

// the ND_CAST arm of the whitelist below. Handles all four
// direction combinations a cast can take across the size>16 boundary; every
// other cast (both sides <=128 bits, or neither side TY_BITINT at all) never
// reaches here -- see serialize_wide_bitint_expr's own gate.
static bool serialize_wide_bitint_cast(FILE *f, VirtualMachine *vm,
                                       SerializeContext *ctx, Node *node,
                                       int seq) {
    Type *dst      = node->ty;
    Type *src      = node->lhs->ty;
    bool  dst_wide = ty_is_super_wide_bitint(dst);
    bool  src_wide = ty_is_super_wide_bitint(src);

    if (src_wide && dst_wide) {
        // wide -> wide: a direct multi-word extend/truncate, no bridging.
        int words_src = src->size / 8, words_dst = dst->size / 8;
        fprintf(f, "({ __cccc_bi%d __cccc_bi_a%d = (", words_src, seq);
        serialize_expr(f, vm, ctx, node->lhs, 0);
        fprintf(f,
                "); __cccc_bi%d __cccc_bi_r%d; __cccc_bitint_extend("
                "__cccc_bi_r%d.w, __cccc_bi_a%d.w, %d, %d, %d, %d, %d); "
                "__cccc_bi_r%d; })",
                words_dst, seq, seq, seq, words_src, src->bit_width, words_dst,
                dst->bit_width, !src->is_unsigned ? 1 : 0, seq);
        return true;
    }

    if (dst_wide) {
        int words = dst->size / 8;
        if (is_flonum(src)) {
            // float/double/long double -> wide: bounce through a raw bit
            // pattern (matches __cccc_bitint_from_double/to_double's own
            // long-long-not-double interface, chosen so this file's
            // interface doesn't need to change to add wide-_BitInt support,
            // see src/stdlib/wide_bitint.c's own comment).
            fprintf(f,
                    "({ __cccc_bi%d __cccc_bi_r%d; __cccc_bitint_from_double("
                    "__cccc_bi_r%d.w, __cccc_double_to_bits((double)(",
                    words, seq, seq);
            serialize_expr(f, vm, ctx, node->lhs, 0);
            fprintf(f, ")), %d, %d, %d); __cccc_bi_r%d; })", words,
                    dst->bit_width, !dst->is_unsigned ? 1 : 0, seq);
            return true;
        }
        // int/narrow-BitInt/__int128 -> wide: bridge to 2 words at 128 bits
        // (sign/zero-extended per src's own signedness by the ordinary C
        // cast in the bridge), then extend to the real destination width.
        fprintf(f, "({ ");
        serialize_wide_bitint_int_bridge(f, vm, ctx, node->lhs,
                                         !src->is_unsigned, seq);
        fprintf(f,
                " __cccc_bi%d __cccc_bi_r%d; __cccc_bitint_extend("
                "__cccc_bi_r%d.w, __cccc_bi_sw%d, 2, 128, %d, %d, %d); "
                "__cccc_bi_r%d; })",
                words, seq, seq, seq, words, dst->bit_width,
                !src->is_unsigned ? 1 : 0, seq);
        return true;
    }

    // src_wide, !dst_wide: wide -> int/float/_Bool/__int128-or-narrower.
    int words = src->size / 8;
    if (dst->kind == TY_BOOL) {
        fprintf(f, "({ __cccc_bi%d __cccc_bi_a%d = (", words, seq);
        serialize_expr(f, vm, ctx, node->lhs, 0);
        fprintf(f, "); __cccc_bitint_nonzero(__cccc_bi_a%d.w, %d); })", seq,
                words);
        return true;
    }
    if (is_flonum(dst)) {
        fprintf(f, "((");
        serialize_type(f, ctx, dst);
        fprintf(f, ")({ __cccc_bi%d __cccc_bi_a%d = (", words, seq);
        serialize_expr(f, vm, ctx, node->lhs, 0);
        fprintf(f,
                "); __cccc_bits_to_double(__cccc_bitint_to_double("
                "__cccc_bi_a%d.w, %d, %d, %d)); }))",
                seq, words, src->bit_width, !src->is_unsigned ? 1 : 0);
        return true;
    }
    // Any other destination (int/narrow-BitInt/__int128/pointer): extend
    // the source down to its own low 2 words (128 bits) -- correct for any
    // dst width, since a narrowing conversion only ever keeps the low bits
    // and a plain C (T) cast on the reassembled 128-bit value truncates the
    // rest exactly like an ordinary narrowing conversion would. The dst-side
    // mask wrapper (serialize_expr, bitint_mask -- ND_CAST is in that set) still runs around this
    // whole call for a dst bit_width that isn't a multiple of 8, since that
    // logic lives in the public serialize_expr() entry point, not here.
    fprintf(f, "((");
    serialize_type(f, ctx, dst);
    fprintf(f, ")({ __cccc_bi%d __cccc_bi_a%d = (", words, seq);
    serialize_expr(f, vm, ctx, node->lhs, 0);
    fprintf(f,
            "); uint64_t __cccc_bi_e%d[2]; __cccc_bitint_extend("
            "__cccc_bi_e%d, __cccc_bi_a%d.w, %d, %d, 2, 128, %d); "
            "((unsigned __int128)__cccc_bi_e%d[1] << 64) | __cccc_bi_e%d[0]; "
            "}))",
            seq, seq, seq, words, src->bit_width, !src->is_unsigned ? 1 : 0,
            seq, seq);
    return true;
}

// the value-producing whitelist itself. Mirrors
// src/core/codegen_expr.c's own wide-_BitInt arms one-for-one; see that file's
// ND_* switch (codegen_ expr.c:1162 hard-errors on anything not implemented
// there, making this whitelist provably exhaustive). Prints nothing and returns
// false when `node` doesn't touch a size>16 _BitInt at all --
// serialize_expr_raw falls through to its ordinary switch unchanged.
//
// Every arm stages its operand(s) into a __cccc_biK temporary via a GNU
// statement expression rather than taking their address in place --
// mandatory, not stylistic: an array member (`.w`) of a struct *rvalue*
// (the result of a nested lowering, a function call, ...) does not decay to
// a usable pointer the way an lvalue's does. A nested wide-_BitInt
// sub-expression needs no special handling: the plain serialize_expr() calls
// below re-enter serialize_expr_raw for that sub-node, which re-enters this
// same dispatcher.
static bool serialize_wide_bitint_expr(FILE *f, VirtualMachine *vm,
                                       SerializeContext *ctx, Node *node) {
    Type *ty           = node->ty;
    bool  result_wide  = ty_is_super_wide_bitint(ty);
    Type *operand_ty   = node->lhs ? node->lhs->ty : NULL;
    bool  operand_wide = ty_is_super_wide_bitint(operand_ty);

    switch (node->kind) {
        case ND_NUM:
            if (!result_wide || !node_lit(node)->wide_digits)
                return false;
            break;
        case ND_NEG:
        case ND_BITNOT:
        case ND_ADD:
        case ND_SUB:
        case ND_MUL:
        case ND_BITAND:
        case ND_BITOR:
        case ND_BITXOR:
        case ND_DIV:
        case ND_MOD:
        case ND_EQ:
        case ND_NE:
        case ND_LT:
        case ND_LE:
            if (!operand_wide)
                return false;
            break;
        case ND_SHL:
        case ND_SHR:
            if (!result_wide)
                return false;
            break;
        case ND_CAST:
            if (!operand_wide && !result_wide)
                return false;
            break;
        default:
            return false;
    }

    int seq = ctx->wide_bitint_seq++;

    switch (node->kind) {
        case ND_NUM: {
            int words = ty->size / 8;
            fprintf(f,
                    "({ __cccc_bi%d __cccc_bi_r%d; __cccc_bitint_from_str("
                    "__cccc_bi_r%d.w, \"%s\", %d, %d, %d); __cccc_bi_r%d; })",
                    words, seq, seq, node_lit(node)->wide_digits,
                    node_lit(node)->wide_base, words, ty->bit_width, seq);
            return true;
        }
        case ND_NEG:
        case ND_BITNOT: {
            int         words  = operand_ty->size / 8;
            const char *helper = node->kind == ND_NEG ? "__cccc_bitint_neg"
                                                      : "__cccc_bitint_not";
            fprintf(f, "({ __cccc_bi%d __cccc_bi_a%d = (", words, seq);
            serialize_expr(f, vm, ctx, node->lhs, 0);
            fprintf(f,
                    "), __cccc_bi_r%d; %s(__cccc_bi_r%d.w, __cccc_bi_a%d.w, "
                    "%d, %d); __cccc_bi_r%d; })",
                    seq, helper, seq, seq, words, operand_ty->bit_width, seq);
            return true;
        }
        case ND_ADD:
        case ND_SUB:
        case ND_MUL:
        case ND_BITAND:
        case ND_BITOR:
        case ND_BITXOR:
        case ND_DIV:
        case ND_MOD: {
            int         words   = operand_ty->size / 8;
            bool        signedv = !operand_ty->is_unsigned;
            const char *helper  = NULL;
            switch (node->kind) {
                case ND_ADD:
                    helper = "__cccc_bitint_add";
                    break;
                case ND_SUB:
                    helper = "__cccc_bitint_sub";
                    break;
                case ND_MUL:
                    helper = "__cccc_bitint_mul";
                    break;
                case ND_BITAND:
                    helper = "__cccc_bitint_and";
                    break;
                case ND_BITOR:
                    helper = "__cccc_bitint_or";
                    break;
                case ND_BITXOR:
                    helper = "__cccc_bitint_xor";
                    break;
                case ND_DIV:
                    helper =
                        signedv ? "__cccc_bitint_sdiv" : "__cccc_bitint_udiv";
                    break;
                case ND_MOD:
                    helper =
                        signedv ? "__cccc_bitint_smod" : "__cccc_bitint_umod";
                    break;
                default:
                    break;
            }
            fprintf(f, "({ __cccc_bi%d __cccc_bi_a%d = (", words, seq);
            serialize_expr(f, vm, ctx, node->lhs, 0);
            fprintf(f, "), __cccc_bi_b%d = (", seq);
            serialize_expr(f, vm, ctx, node->rhs, 0);
            fprintf(f,
                    "), __cccc_bi_r%d; %s(__cccc_bi_r%d.w, __cccc_bi_a%d.w, "
                    "__cccc_bi_b%d.w, %d, %d); __cccc_bi_r%d; })",
                    seq, helper, seq, seq, seq, words, operand_ty->bit_width,
                    seq);
            return true;
        }
        case ND_SHL:
        case ND_SHR: {
            int         words   = ty->size / 8;
            bool        signedv = !ty->is_unsigned;
            const char *helper =
                node->kind == ND_SHL
                    ? "__cccc_bitint_shl"
                    : (signedv ? "__cccc_bitint_sshr" : "__cccc_bitint_ushr");
            fprintf(f, "({ __cccc_bi%d __cccc_bi_a%d = (", words, seq);
            serialize_expr(f, vm, ctx, node->lhs, 0);
            fprintf(f,
                    "), __cccc_bi_r%d; %s(__cccc_bi_r%d.w, __cccc_bi_a%d.w, "
                    "(long long)(",
                    seq, helper, seq, seq);
            serialize_expr(f, vm, ctx, node->rhs, 0);
            fprintf(f, "), %d, %d); __cccc_bi_r%d; })", words, ty->bit_width,
                    seq);
            return true;
        }
        case ND_EQ:
        case ND_NE:
        case ND_LT:
        case ND_LE: {
            int         words   = operand_ty->size / 8;
            bool        signedv = !operand_ty->is_unsigned;
            const char *cmpop   = node->kind == ND_EQ   ? "=="
                                  : node->kind == ND_NE ? "!="
                                  : node->kind == ND_LT ? "<"
                                                        : "<=";
            fprintf(f, "({ __cccc_bi%d __cccc_bi_a%d = (", words, seq);
            serialize_expr(f, vm, ctx, node->lhs, 0);
            fprintf(f, "), __cccc_bi_b%d = (", seq);
            serialize_expr(f, vm, ctx, node->rhs, 0);
            fprintf(f,
                    "); __cccc_bitint_cmp(__cccc_bi_a%d.w, __cccc_bi_b%d.w, "
                    "%d, %d, %d) %s 0; })",
                    seq, seq, words, operand_ty->bit_width, signedv ? 1 : 0,
                    cmpop);
            return true;
        }
        case ND_CAST:
            return serialize_wide_bitint_cast(f, vm, ctx, node, seq);
        default:
            return false;
    }
}

// ---------- members of opaque-storage aggregates ----------
//
// A struct/union with a _BitInt(N>128) bit-field is emitted as a byte array
// (type_needs_opaque_storage, serialize_type.c), so its members don't exist
// in the host C. Every access is rewritten against CCCC's own layout:
//   plain member   (*(T *)((unsigned char *)&base + offset)), spelled through
//                  a may_alias typedef so serialize_type_decl() writes T
//   bit-field      __cccc_bitfield_extract / __cccc_bitfield_insert, the
//                  runtime the VM already uses (src/stdlib/wide_bitint.c)
// An rvalue base (`f().x`) is copied into a temporary first.

static bool opaque_member_access(Node *node) {
    return node && node->kind == ND_MEMBER && node->member && node->lhs &&
           type_needs_opaque_storage(node->lhs->ty);
}

typedef struct {
    Node *base;
    int   seq;
    bool  staged;
} OpaqueBase;

static void opaque_base_begin(FILE *f, VirtualMachine *vm,
                              SerializeContext *ctx, OpaqueBase *ob,
                              Node *base) {
    ob->base   = base;
    ob->seq    = ctx->wide_bitint_seq++;
    ob->staged = !node_is_lvalue(base, 0);
    if (!ob->staged)
        return;
    fprintf(f, "({ __typeof__(");
    serialize_expr(f, vm, ctx, base, 0);
    fprintf(f, ") __cccc_ob%d = (", ob->seq);
    serialize_expr(f, vm, ctx, base, 0);
    fprintf(f, "); ");
}

static void opaque_base_end(FILE *f, OpaqueBase *ob) {
    if (ob->staged)
        fprintf(f, "; })");
}

// Offset of the unnamed members the base access passes through: an anonymous
// struct/union member of an ordinary aggregate is transparent in the emitted C,
// so its own offset has to be added by hand. One of an opaque aggregate is
// already addressed by its offset.
static int opaque_anon_offset(Node *base) {
    int off = 0;
    for (; base && base->kind == ND_MEMBER && base->member &&
           !base->member->name && !opaque_member_access(base);
         base = base->lhs)
        off += base->member->offset;
    return off;
}

// Address of the member's storage as `unsigned char *`.
static void opaque_member_addr(FILE *f, VirtualMachine *vm,
                               SerializeContext *ctx, OpaqueBase *ob,
                               Member *m) {
    fprintf(f, "((unsigned char *)&");
    if (ob->staged)
        fprintf(f, "__cccc_ob%d", ob->seq);
    else {
        fprintf(f, "(");
        serialize_expr(f, vm, ctx, ob->base, 0);
        fprintf(f, ")");
    }
    fprintf(f, " + %d)", m->offset + opaque_anon_offset(ob->base));
}

// gcc ignores (and warns about) attributes on a typedef of a struct.
static bool opaque_type_takes_attrs(Type *ty) {
    while (ty->kind == TY_ARRAY)
        ty = ty->base;
    return ty->kind != TY_STRUCT && ty->kind != TY_UNION &&
           !(ty->kind == TY_BITINT && ty->size > 16);
}

static void serialize_opaque_plain_member(FILE *f, VirtualMachine *vm,
                                          SerializeContext *ctx, Node *node) {
    Member    *m = node->member;
    OpaqueBase ob;
    opaque_base_begin(f, vm, ctx, &ob, node->lhs);
    char name[32];
    snprintf(name, sizeof name, "__cccc_m%d", ob.seq);
    fprintf(f, "(*({ typedef ");
    serialize_type_decl(f, ctx, m->ty, name);
    if (opaque_type_takes_attrs(m->ty)) {
        bool unaligned =
            m->ty->align > 1 && (m->offset % m->ty->align != 0 ||
                                 node->lhs->ty->align < m->ty->align);
        fprintf(f, " __attribute__((may_alias%s))",
                unaligned ? ", aligned(1)" : "");
    }
    fprintf(f, "; (%s *)", name);
    opaque_member_addr(f, vm, ctx, &ob, m);
    fprintf(f, "; }))");
    opaque_base_end(f, &ob);
}

// Declares `__cccc_bfr<seq>` holding the extracted field value, then yields
// it as a value of the declared type.
static void opaque_bitfield_extract(FILE *f, SerializeContext *ctx, Member *m,
                                    const char *addr, int seq) {
    Type *ty    = m->ty;
    int   words = ty->size > 16 ? ty->size / 8 : (ty->size > 8 ? 2 : 1);
    if (ty->size > 16)
        fprintf(f, "__cccc_bi%d __cccc_bfr%d; ", words, seq);
    else
        fprintf(f, "uint64_t __cccc_bfr%d[2]; ", seq);
    fprintf(f, "__cccc_bitfield_extract(__cccc_bfr%d%s, %s, %d, %d, %d, %d); ",
            seq, ty->size > 16 ? ".w" : "", addr, m->bit_offset, m->bit_width,
            words, ty->is_unsigned ? 0 : 1);
    if (ty->size > 16)
        fprintf(f, "__cccc_bfr%d", seq);
    else {
        fprintf(f, "(");
        serialize_type(f, ctx, ty);
        if (ty->size > 8)
            fprintf(f,
                    ")(((unsigned __int128)__cccc_bfr%d[1] << 64) | "
                    "__cccc_bfr%d[0])",
                    seq, seq);
        else
            fprintf(f, ")__cccc_bfr%d[0]", seq);
    }
}

static void serialize_opaque_bitfield_read(FILE *f, VirtualMachine *vm,
                                           SerializeContext *ctx, Node *node) {
    OpaqueBase ob;
    opaque_base_begin(f, vm, ctx, &ob, node->lhs);
    fprintf(f, "({ unsigned char *__cccc_bfb%d = ", ob.seq);
    opaque_member_addr(f, vm, ctx, &ob, node->member);
    fprintf(f, "; ");
    char addr[32];
    snprintf(addr, sizeof addr, "__cccc_bfb%d", ob.seq);
    opaque_bitfield_extract(f, ctx, node->member, addr, ob.seq);
    fprintf(f, "; })");
    opaque_base_end(f, &ob);
}

// `base.f = rhs` on a bit-field: store the low bit_width bits, yield the
// stored (truncated) field value.
static void serialize_opaque_bitfield_write(FILE *f, VirtualMachine *vm,
                                            SerializeContext *ctx, Node *node,
                                            bool discard) {
    Node   *lhs = node->lhs;
    Member *m   = lhs->member;
    Type   *ty  = m->ty;
    int     seq = ctx->wide_bitint_seq++;
    if (!node_is_lvalue(lhs->lhs, 0))
        serialize_fail(vm, node->tok, "cannot serialize an assignment to a "
                       "bit-field of a non-lvalue in native mode");
    OpaqueBase ob = {lhs->lhs, seq, false};
    fprintf(f, "({ ");
    if (ty->size > 16)
        fprintf(f, "__cccc_bi%d __cccc_bfv%d = (", (int)(ty->size / 8), seq);
    else {
        serialize_type(f, ctx, ty);
        fprintf(f, " __cccc_bfv%d = (", seq);
    }
    serialize_expr(f, vm, ctx, node->rhs, 0);
    fprintf(f, "); ");
    if (ty->size > 16)
        ; // __cccc_bfv<seq>.w is the source buffer
    else if (ty->size > 8)
        fprintf(f,
                "uint64_t __cccc_bfw%d[2] = { (uint64_t)__cccc_bfv%d, "
                "(uint64_t)((unsigned __int128)__cccc_bfv%d >> 64) }; ",
                seq, seq, seq);
    else
        fprintf(f, "uint64_t __cccc_bfw%d[2] = { (uint64_t)__cccc_bfv%d, 0 }; ",
                seq, seq);
    fprintf(f, "unsigned char *__cccc_bfb%d = ", seq);
    opaque_member_addr(f, vm, ctx, &ob, m);
    fprintf(f, "; __cccc_bitfield_insert(__cccc_bfb%d, ", seq);
    if (ty->size > 16)
        fprintf(f, "__cccc_bfv%d.w", seq);
    else
        fprintf(f, "__cccc_bfw%d", seq);
    fprintf(f, ", %d, %d);", m->bit_offset, m->bit_width);
    if (!discard) {
        char addr[32];
        snprintf(addr, sizeof addr, "__cccc_bfb%d", seq);
        fprintf(f, " ");
        opaque_bitfield_extract(f, ctx, m, addr, seq);
        fprintf(f, ";");
    }
    fprintf(f, " })");
}

static bool opaque_bitfield_assign(Node *node) {
    return node && node->kind == ND_ASSIGN && opaque_member_access(node->lhs) &&
           node->lhs->member->is_bitfield;
}

// A comma yields an rvalue in C, so a block-scope compound literal (lowered to
// `(init..., tmp)`) is not assignable as spelled. Re-root the target on
// `*(init..., &tmp)`, keeping any `.member` shell outside the `&`.
static void serialize_assign_target(FILE *f, VirtualMachine *vm,
                                    SerializeContext *ctx, Node *lhs,
                                    int parent_prec) {
    Node *base = lhs;
    while (base && base->kind == ND_MEMBER)
        base = base->lhs;
    if (!base || base->kind != ND_COMMA || is_noop_expr(base->lhs) ||
        is_noop_expr(base->rhs) || !addr_comma_tail_is_lvalue(base)) {
        serialize_expr(f, vm, ctx, lhs, parent_prec);
        return;
    }
    Node addr  = {.kind = ND_ADDR, .lhs = base, .ty = pointer_to(vm, base->ty)};
    Node deref = {.kind = ND_DEREF, .lhs = &addr, .ty = base->ty};
    int  depth = 0;
    for (Node *p = lhs; p != base; p = p->lhs)
        depth++;
    Node copies[depth ? depth : 1];
    int  used = 0;
    serialize_expr(f, vm, ctx, shell_reroot(lhs, base, &deref, copies, &used),
                   parent_prec);
    for (int i = 0; i < used; i++)
        seq_forget(ctx, &copies[i]);
    seq_forget(ctx, &addr);
    seq_forget(ctx, &deref);
}

static void serialize_type_cast(FILE *f, SerializeContext *ctx, Type *ty) {
    fprintf(f, "(");
    serialize_type(f, ctx, ty);
    fprintf(f, ")");
}

// gcc converts a scalar only when it is sure of the value, so its cast to the
// element type is always printed.
static void serialize_vector_operand(FILE *f, VirtualMachine *vm,
                                     SerializeContext *ctx, Node *n) {
    if (!n->ty->is_vector)
        serialize_type_cast(f, ctx, n->ty);
    fprintf(f, "(");
    serialize_expr(f, vm, ctx, n, 0);
    fprintf(f, ")");
}

// The host compilers give a comparison different types, so its own is printed.
static void serialize_vector_op(FILE *f, VirtualMachine *vm,
                                SerializeContext *ctx, Node *node) {
    int  op      = (int)node->val;
    bool compare = is_vector_compare(op);
    if (op == VECTOR_CONVERT) {
        fprintf(f, "__builtin_convertvector(");
        serialize_vector_operand(f, vm, ctx, node->lhs);
        fprintf(f, ", ");
        serialize_type(f, ctx, node->ty);
        fprintf(f, ")");
        return;
    }
    if (op == VECTOR_SHUFFLE) {
        fprintf(f, "(");
        serialize_type_cast(f, ctx, node->ty);
        fprintf(f, "__builtin_shufflevector(");
        serialize_vector_operand(f, vm, ctx, node->lhs);
        fprintf(f, ", ");
        serialize_vector_operand(f, vm, ctx, node->rhs);
        for (Node *n = node->args; n; n = n->next)
            fprintf(f, ", %lld", (long long)n->val);
        fprintf(f, "))");
        return;
    }
    fprintf(f, "(");
    if (compare || op == ND_CAST)
        serialize_type_cast(f, ctx, node->ty);
    if (compare)
        fprintf(f, "(");
    if (node->rhs)
        serialize_vector_operand(f, vm, ctx, node->lhs);
    if (op != ND_CAST)
        fprintf(f, node->rhs ? " %s " : "%s", vector_op_symbol(op));
    if (node->rhs || node->lhs->ty->is_vector) {
        serialize_vector_operand(f, vm, ctx, node->rhs ? node->rhs : node->lhs);
    } else {
        fprintf(f, "(");
        serialize_expr(f, vm, ctx, node->lhs, 0);
        fprintf(f, ")");
    }
    fprintf(f, compare ? "))" : ")");
}

// Serialize an expression
static void serialize_expr_raw(FILE *f, VirtualMachine *vm,
                               SerializeContext *ctx, Node *node,
                               int parent_prec) {
    (void)vm; // May be used later

    if (!node) {
        fprintf(f, "/* NULL */");
        return;
    }

    // a va_start/va_arg/va_copy/va_end node (Node.va_form, src/
    // ast.h) always prints as the real host <stdarg.h> call instead of
    // walking its own VM-ABI impl subtree -- checked before node_prec is
    // computed from node->kind, since that kind (whatever the impl
    // expression's own root operator happens to be -- ND_STMT_EXPR,
    // ND_COND, ND_ASSIGN, ...) has nothing to do with this call's own
    // precedence (highest, like any other function call). No on-demand
    // #include is needed the way needed one: unlike a
    // reflection-API builder resolving memcpy/size_t with no source-level
    // #include at all, va_start/va_arg/va_copy/va_end only exist as macros
    // -- reaching this node at all requires the user's own
    // `#include <stdarg.h>`/`"stdarg.h"` to already be in the TU (for the
    // macro expansion to have happened), and that line is auto-captured
    // and replayed like any ordinary header; include/stdarg.h's own
    // `#include_next` hand-off (the follow-on) already resolves it
    // to the real host header whenever a genuine host compiler (not
    // CCCC's own preprocessor) is the one reading it.
    if (node_misc(node)->va_form != VA_NONE) {
        switch (node_misc(node)->va_form) {
            case VA_START:
                fprintf(f, "va_start(");
                serialize_expr(f, vm, ctx, node_misc(node)->va_ap, 2);
                if (node_misc(node)->va_last) {
                    fprintf(f, ", ");
                    serialize_expr(f, vm, ctx, node_misc(node)->va_last, 2);
                }
                fprintf(f, ")");
                return;
            case VA_ARG:
                fprintf(f, "va_arg(");
                serialize_expr(f, vm, ctx, node_misc(node)->va_ap, 2);
                fprintf(f, ", ");
                serialize_type(f, ctx,
                               va_arg_promoted_type(node_misc(node)->va_type));
                fprintf(f, ")");
                return;
            case VA_COPY:
                fprintf(f, "va_copy(");
                serialize_expr(f, vm, ctx, node_misc(node)->va_ap, 2);
                fprintf(f, ", ");
                serialize_expr(f, vm, ctx, node_misc(node)->va_src, 2);
                fprintf(f, ")");
                return;
            case VA_END:
                fprintf(f, "va_end(");
                serialize_expr(f, vm, ctx, node_misc(node)->va_ap, 2);
                fprintf(f, ")");
                return;
            default:
                break;
        }
    }

    // multi-word _BitInt(N>128) lowering. `!x`/`x && y`/`x || y` need
    // their own hook here (not serialize_wide_bitint_expr's whitelist below):
    // the result is always a plain int, so there's no single "does this node
    // touch a wide type" test that works for a binary op whose two operands
    // can be wide independently of one another. A statement expression is
    // always a primary expression (highest precedence), so none of these
    // three need node_prec/need_parens below.
    if (node->kind == ND_NOT && node->lhs &&
        ty_is_super_wide_bitint(node->lhs->ty)) {
        fprintf(f, "(!");
        serialize_wide_bitint_truth(f, vm, ctx, node->lhs);
        fprintf(f, ")");
        return;
    }
    if ((node->kind == ND_LOGAND || node->kind == ND_LOGOR) &&
        ((node->lhs && ty_is_super_wide_bitint(node->lhs->ty)) ||
         (node->rhs && ty_is_super_wide_bitint(node->rhs->ty)))) {
        fprintf(f, "(");
        if (!serialize_wide_bitint_truth(f, vm, ctx, node->lhs))
            serialize_expr(f, vm, ctx, node->lhs, 4);
        fprintf(f, " %s ", node->kind == ND_LOGAND ? "&&" : "||");
        if (!serialize_wide_bitint_truth(f, vm, ctx, node->rhs))
            serialize_expr(f, vm, ctx, node->rhs, 4);
        fprintf(f, ")");
        return;
    }
    // The value-producing whitelist (arithmetic/bitwise/compare/cast/wb
    // literal) -- see serialize_wide_bitint_expr's own comment.
    if (serialize_wide_bitint_expr(f, vm, ctx, node))
        return;

    // Members of an opaque-storage aggregate.
    if (opaque_member_access(node)) {
        if (node->member->is_bitfield)
            serialize_opaque_bitfield_read(f, vm, ctx, node);
        else
            serialize_opaque_plain_member(f, vm, ctx, node);
        return;
    }
    if (opaque_bitfield_assign(node)) {
        serialize_opaque_bitfield_write(f, vm, ctx, node, false);
        return;
    }

    int  node_prec   = get_precedence(node->kind);
    bool need_parens = (node_prec < parent_prec);

    if (need_parens)
        fprintf(f, "(");

    switch (node->kind) {
        case ND_NUM:
            if (node->ty && is_decimal(node->ty)) {
                // node->fval/val are never populated for a decimal
                // literal (see tokenize.c) -- dec_digits plus the
                // width-appropriate suffix is the only way to round-trip it
                // back to valid C source.
                const char *suffix = dec_width_code(node->ty) == 0   ? "df"
                                     : dec_width_code(node->ty) == 1 ? "dd"
                                                                     : "dl";
                fprintf(f, "%s%s",
                        node_lit(node)->dec_digits ? node_lit(node)->dec_digits
                                                   : "0",
                        suffix);
            } else if (node->ty && is_float16(node->ty)) {
                serialize_float16_literal(f, (double)node_lit(node)->fval);
            } else if (node->ty && is_flonum(node->ty)) {
                // this used to funnel every flonum type -- TY_FLOAT,
                // TY_DOUBLE and TY_LDOUBLE alike -- through a single unsuffixed
                // `%Lg` (default 6 significant digits), losing both precision
                // (e.g. DBL_MAX round-tripped as the text "1.79769e+308") and,
                // for TY_FLOAT/TY_LDOUBLE, the type entirely (a `1.0f` or
                // `1.0L` literal re-emitted as a plain double constant).
                // node->fval is always long double; TY_DOUBLE's %g conversion
                // needs an explicit (double) cast -- passing a long double to a
                // non-L conversion is undefined varargs behavior, harmless on
                // platforms where long double == double (aarch64) but wrong on
                // x86_64. Mirrors serialize_init_bytes's TY_FLOAT/TY_DOUBLE
                // arms (this is the ND_NUM/expression-literal counterpart of
                // that global-initializer path).
                if (node->ty->kind == TY_FLOAT) {
                    if (!serialize_flonum_special(f, node_lit(node)->fval,
                                                  "f", node_lit(node)->snan)) {
                        char buf[64];
                        format_float_literal(buf, sizeof buf,
                                             (double)node_lit(node)->fval);
                        fprintf(f, "%sf", buf);
                    }
                } else if (node->ty->kind == TY_LDOUBLE) {
                    // Builtin family name suffix ("l") and the literal suffix
                    // ("L") are cased differently --
                    // __builtin_infl/__builtin_nanl vs. the `L` token suffix --
                    // don't conflate them.
                    if (!serialize_flonum_special(f, node_lit(node)->fval,
                                                  "l", node_lit(node)->snan)) {
                        char buf[64];
                        format_ldouble_literal(buf, sizeof buf,
                                               node_lit(node)->fval);
                        fprintf(f, "%sL", buf);
                    }
                } else { // TY_DOUBLE
                    // same "force a decimal point" fixup
                    // format_float_literal/format_ldouble_literal already apply
                    // for TY_FLOAT/TY_LDOUBLE -- this arm used to print a bare
                    // %.17g with no fixup at all, so an integral value like
                    // 55.0 serialized as "55", read back by a real host
                    // compiler as an *integer* literal. Harmless under an
                    // enclosing (double) cast, a wrong answer wherever the
                    // literal's own text is what supplies its type (e.g. a
                    // double vararg passed positionally).
                    if (!serialize_flonum_special(f, node_lit(node)->fval,
                                                  "", node_lit(node)->snan)) {
                        char buf[64];
                        format_double_literal(buf, sizeof buf,
                                              (double)node_lit(node)->fval);
                        fprintf(f, "%s", buf);
                    }
                }
            } else if (node_misc(node)->layout_ty &&
                       (node->ty && !node->ty->is_unsigned &&
                                node_misc(node)->layout_is_align ==
                                    LAYOUT_SIZEOF
                            ? serialize_signed_layout_const(
                                  f, ctx, node_misc(node)->layout_ty)
                            : serialize_layout_const(
                                  f, ctx, node_misc(node)->layout_ty,
                                  node_misc(node)->layout_is_align))) {
                // this ND_NUM was folded from sizeof/_Alignof of a
                // type whose own definition is suppressed elsewhere in
                // this TU (a from_include struct/union, or something that
                // transitively contains one -- see
                // type_layout_is_host_owned()) in favor of the replayed
                // #include's real host layout. The folded literal here
                // (CCCC's own, possibly smaller, projection) would go
                // stale the moment that suppression takes effect --
                // test_sys_mount_statfs.c is the confirmed case: a
                // `malloc(sizeof(struct statfs) + tail)` sized against the
                // guest's ~56-byte projection hands the real, much larger
                // host `statfs()` an undersized buffer. serialize_layout_
                // const() re-emits the operator textually instead, so the
                // *host's* sizeof/_Alignof is what the emitted C actually
                // evaluates -- primary-precedence, so no parenthesization
                // is needed at any parent_prec. Its own internal
                // type_has_printable_name() check is the fallback guard: an
                // anonymous from_include aggregate with no tag/typedef
                // would otherwise force serialize_type() to print a
                // re-derived body right here, reinstating CCCC's own
                // projection -- strictly worse than the literal this is
                // trying to fix, so that case falls through to the
                // ordinary folded-literal path below instead (nothing was
                // printed; serialize_layout_const() returned false).
                //
                // closed three more of this same residual: array
                // dimensions, case labels, and enum values now share this
                // exact helper (see their own call sites). Bitfield widths,
                // _Static_assert, and a global initializer's byte image
                // remain -- see docs/native.md's own entry for why those
                // three are not merely deferred.
            } else if (node->ty && node->ty->kind == TY_BITINT &&
                       node->ty->bit_width > 64 &&
                       node_lit(node)->wide_digits) {
                // a wb/uwb literal beyond 64 bits carries its full
                // precision out-of-band in wide_digits/wide_base (ast.h) --
                // node->val alone is truncated to 64 bits by the tokenizer
                // (tokenize.c). Only the VM path previously consumed
                // wide_digits (codegen_expr.c); this arm is the -m/a native build
                // counterpart. bit_width > 128 doesn't reach here:
                // serialize_wide_bitint_expr() handles it first.
                unsigned __int128 v = decode_wide_digits(
                    node_lit(node)->wide_digits, node_lit(node)->wide_base);
                fprintf(f,
                        "((%s%s)(((unsigned __int128)0x%llxULL << 64) | "
                        "0x%llxULL))",
                        node->ty->is_unsigned ? "unsigned " : "", "__int128",
                        (unsigned long long)(uint64_t)(v >> 64),
                        (unsigned long long)(uint64_t)v);
            } else if (node->ty && is_integer(node->ty)) {
                // the old unconditional `%lld` of the raw bit pattern
                // had two failures for a folded integer literal. (1) An
                // unsigned 64-bit value >= 2^63 (e.g. 18446744073709551615ULL,
                // ULLONG_MAX) prints its reinterpreted-as-signed text with no
                // `U`/`ULL` suffix, so a real host compiler reads it back as a
                // negative `int` -- a later implicit conversion (e.g. to
                // double) then produces the wrong value. Confirmed via
                // test_unsigned_int_to_float_conversion.c. (2) INT64_MIN
                // itself (-9223372036854775808) isn't a valid signed literal
                // token at all -- the host warns "integer literal is too
                // large to be represented in a signed integer type,
                // interpreting as unsigned" and silently reinterprets it.
                // Emitting a width/sign-accurate suffix always (not only when
                // the value would otherwise misparse) also matters for a
                // partially folded expression: `sizeof(x) - 1` folding to
                // `8ULL` vs. plain `8` changes a later subtraction from
                // unsigned-huge to signed -2.
                //
                // A negative node->val can only reach here via constant
                // folding -- a literal `-1` as written in source parses as
                // ND_NEG(ND_NUM(1)), not a single ND_NUM with val == -1 (see
                //-adjacent note near line 1677 below).
                if (node->ty->is_unsigned) {
                    uint64_t uv = (uint64_t)node->val;
                    // Mask to the type's true width first -- a narrow
                    // unsigned value may have arrived here sign-extended
                    // (serialize_init_bytes does the same narrow-type
                    // sign-extension at its own ND_NUM-adjacent site), and
                    // 1ULL << 64 is UB so the size==8 case must skip the mask
                    // entirely.
                    if (node->ty->size < 8)
                        uv &= (1ULL << (node->ty->size * 8)) - 1;
                    fprintf(f, "%llu%s", (unsigned long long)uv,
                            node->ty->size == 8 ? "ULL" : "U");
                } else if (node->val == INT64_MIN) {
                    // The only spelling a host compiler accepts for the most
                    // negative signed 64-bit value -- a bare
                    // "-9223372036854775808" token is parsed as unary minus
                    // applied to a positive literal one past LLONG_MAX.
                    fprintf(f, "(-9223372036854775807LL - 1)");
                } else {
                    fprintf(f, "%lld%s", (long long)node->val,
                            node->ty->size == 8 ? "LL" : "");
                }
            } else
                // A folded null-pointer constant (TY_PTR/TY_NULLPTR_T) or a
                // node with no type reaches here -- plain decimal text (e.g.
                // "0") is valid C in either context, no suffix needed.
                fprintf(f, "%lld", (long long)node->val);
            break;

        case ND_VAR:
            if (node->var) {
                // A dotted `.L..N` name means "anonymous global"
                // (new_anon_gvar, parse.c) -- shared by string literals, static
                // locals, and compound literals. Only a genuine string
                // literal inlines as string text here; the other two are
                // renamed to a valid identifier and given a real definition by
                // rename_anon_globals() before this ever runs, so they hit the
                // plain `fprintf(f, "%s", ...)` fallback below like any other
                // named var.
                if (node->var->is_string_literal) {
                    // use the global's actual array length, not NUL
                    // termination -- an anonymous string-literal global can
                    // legitimately contain embedded NULs (wide/multi-part
                    // literals, __func__ splicing, etc).
                    Type *lit_ty = node->var->ty;
                    if (lit_ty && lit_ty->kind == TY_ARRAY && lit_ty->base &&
                        (lit_ty->base->size == 2 || lit_ty->base->size == 4))
                        serialize_wide_string(
                            f, node->var->init_data, lit_ty->base->size,
                            lit_ty->base->is_unsigned, lit_ty->array_len);
                    else
                        serialize_string_n(
                            f, node->var->init_data,
                            lit_ty && lit_ty->kind == TY_ARRAY
                                ? lit_ty->size
                                : (int)strlen(node->var->init_data));
                } else if (serialize_block_capture_ref(f, ctx, node->var)) {
                    // handled -- var is captured by the block literal
                    // currently being serialized.
                } else if (serialize_nested_upvar_ref(f, vm, ctx, node->var)) {
                    // handled -- var is an upvar of the nested function
                    // currently being serialized.
                } else if (node->var->is_block_var) {
                    // a __block local's stack slot now holds a heap box
                    // pointer (see serialize_function's hoist loop) -- read
                    // through it so the expression's spelled type matches
                    // node->ty (the variable's declared type, not a pointer to
                    // it). Only reached here for a __block var referenced from
                    // *outside* any block capturing it (or from the same
                    // function that declared it); the captured case above
                    // already applies its own dereference.
                    fprintf(f, "(*%s)", node->var->name);
                } else if (node->var->is_builtin_alloca) {
                    // The host compiler supplies it with no header.
                    fprintf(f, "__builtin_alloca");
                } else if (obj_attr(node->var)->builtin_spelling) {
                    fprintf(f, "%s", obj_attr(node->var)->builtin_spelling);
                } else if (obj_is_reserved_builtin(node->var, "longjmp") ||
                           obj_is_reserved_builtin(node->var, "_longjmp")) {
                    // The call-site spelling (see the ND_FUNCALL arm): plain
                    // `longjmp` is not declared in the generated C.
                    fprintf(f, "_longjmp");
                } else {
                    fprintf(f, "%s", node->var->name);
                }
            } else {
                fprintf(f, "/* unknown_var */");
            }
            break;

        case ND_ADD:
        case ND_SUB: {
            // pointer arithmetic needs (char *)-based casts, not the
            // naively-printed operand types -- see the strip_casts()/
            // node_is_pointerish()/node_is_integerish() comment above.
            Node *lhs_inner = strip_casts(node->lhs);
            Node *rhs_inner = strip_casts(node->rhs);
            bool  lhs_ptr   = node_is_pointerish(lhs_inner);
            bool  rhs_ptr   = node_is_pointerish(rhs_inner);
            bool  lhs_int   = node_is_integerish(lhs_inner);
            bool  rhs_int   = node_is_integerish(rhs_inner);

            if (node->kind == ND_SUB && lhs_ptr && rhs_ptr) {
                // ptr - ptr: new_sub() already wraps this whole node in an
                // outer `(hi - lo) / elemsize` ND_DIV (untouched here) -- only
                // the pointer subtraction itself needs (char *) casts, so the
                // host compiler doesn't scale by its own idea of the element
                // size on top of that division.
                fprintf(f, "((char *)");
                serialize_expr(f, vm, ctx, node->lhs, 14);
                fprintf(f, " - (char *)");
                serialize_expr(f, vm, ctx, node->rhs, 14);
                fprintf(f, ")");
                break;
            }

            if (lhs_ptr && rhs_int) {
                // ptr +/- num: rhs is already the byte-scaled offset new_add()/
                // new_sub() computed (rhs *= sizeof(*ptr)) -- casting the
                // pointer to (char *) before applying it, then casting the
                // whole result back to node->ty, keeps the host from scaling
                // the offset a second time. Print rhs_inner (not node->rhs):
                // the outer cast usual_arith_conv() wrapped it in is a bogus
                // (pointer-typed) cast on an integer offset, and printing it
                // would produce the exact `ptr + (int *)offset` error this
                // fix exists to avoid.
                //
                // node->ty can itself be an array type (e.g. a reflection
                // MakeSubscript() on an array-typed anon global) --
                // serialize_type would print `(int [3])`, and a cast to array
                // type is not valid C. Cast to pointer-to-element instead; the
                // ND_DEREF this node is wrapped in still reads the right value
                // through it.: node->ty can also be TY_VLA (`int[n]`),
                // same fix applies.
                // the cast-back drops pointee qualifiers -- see
                // serialize_offset_cast_type().
                serialize_offset_cast_type(f, vm, ctx, node->ty, node->lhs);
                fprintf(f, "((char *)");
                serialize_expr(f, vm, ctx, node->lhs, 14);
                fprintf(f, " %s ", get_binary_op_str(node->kind));
                serialize_expr(f, vm, ctx, rhs_inner, node_prec + 1);
                fprintf(f, ")");
                break;
            }

            if (node->kind == ND_ADD && rhs_ptr && lhs_int) {
                // num + ptr: new_add() canonicalizes this to ptr + num, but
                // new_add() already canonicalizes this -- handle it
                // defensively.
                // Print lhs_inner for the same reason as above.
                // same array-cast fix as the ptr+num arm above;
                // extends it to TY_VLA (a cast to `int[n]` is equally invalid
                // C).: qualifier-stripping cast-back, as above.
                serialize_offset_cast_type(f, vm, ctx, node->ty, node->rhs);
                fprintf(f, "((char *)");
                serialize_expr(f, vm, ctx, node->rhs, 14);
                fprintf(f, " + ");
                serialize_expr(f, vm, ctx, lhs_inner, node_prec + 1);
                fprintf(f, ")");
                break;
            }

            // Plain arithmetic (int+int, float+float, ...).
            serialize_expr(f, vm, ctx, node->lhs, node_prec);
            fprintf(f, " %s ", get_binary_op_str(node->kind));
            serialize_expr(f, vm, ctx, node->rhs, node_prec + 1);
            break;
        }

        case ND_SHL:
        case ND_SHR:
            // A shift only promotes each operand to `int`, so the ND_CAST
            // arm's kept widening-past-`int` cast decides the shift width:
            // `(long long)x << 32` is 64-bit, `x << 32` is undefined.
            if (!vm->compiler.emit_cbmc && shift_needs_vm_rule(node)) {
                // The VM shifts 64 bits by `count & 63`, then narrows.
                bool left = node->kind == ND_SHL;
                fprintf(f, "((");
                serialize_type(f, ctx, node->ty);
                fprintf(f, ")((%s)(", left || node->ty->is_unsigned
                                          ? "unsigned long long"
                                          : "long long");
                serialize_expr(f, vm, ctx, node->lhs, 0);
                fprintf(f, ") %s ((long long)(", get_binary_op_str(node->kind));
                serialize_expr(f, vm, ctx, node->rhs, 0);
                fprintf(f, ") & 63)))");
                break;
            }
            serialize_expr(f, vm, ctx, node->lhs,
                           operand_prec(node->kind, node->lhs, node_prec));
            fprintf(f, " %s ", get_binary_op_str(node->kind));
            serialize_expr(f, vm, ctx, node->rhs,
                           operand_prec(node->kind, node->rhs, node_prec + 1));
            break;

        case ND_MUL:
        case ND_DIV:
        case ND_MOD:
        case ND_BITAND:
        case ND_BITOR:
        case ND_BITXOR:
        case ND_EQ:
        case ND_NE:
        case ND_LT:
        case ND_LE:
        case ND_LOGAND:
        case ND_LOGOR:
            if (!vm->compiler.emit_cbmc && division_needs_vm_rule(ctx, node)) {
                fprintf(f, "__CCCC_IDIV(");
                serialize_expr(f, vm, ctx, node->lhs, 2);
                fprintf(f, ", ");
                serialize_expr(f, vm, ctx, node->rhs, 2);
                fprintf(f, ", %d)", node->kind == ND_MOD);
                break;
            }
            if (node->kind == ND_MUL && node->ty->kind == TY_BITINT &&
                node->ty->is_unsigned && node->ty->bit_width == 16) {
                // The product may not fit the int the operands promote to.
                fprintf(f, "(unsigned int)");
                serialize_expr(f, vm, ctx, node->lhs, get_precedence(ND_CAST));
            } else {
                serialize_expr(f, vm, ctx, node->lhs,
                               operand_prec(node->kind, node->lhs, node_prec));
            }
            fprintf(f, " %s ", get_binary_op_str(node->kind));
            serialize_expr(f, vm, ctx, node->rhs,
                           operand_prec(node->kind, node->rhs, node_prec + 1));
            break;

        case ND_ASSIGN:
            if (stores_through_host_opaque(ctx, node->lhs))
                serialize_fail(vm, node->tok, "cannot serialize a non-zero "
                               "initializer of a host-owned type in native "
                               "mode: its layout is the host's, not cccc's");
            serialize_assign_target(f, vm, ctx, node->lhs, node_prec);
            fprintf(f, " %s ", get_binary_op_str(node->kind));
            serialize_value_expr(f, vm, ctx, node->rhs, node_prec + 1);
            break;

        case ND_COMMA:
            // Skip null sides — ND_NULL_EXPR , X is not valid C.
            if (is_noop_expr(node->lhs) && is_noop_expr(node->rhs))
                break;
            if (is_noop_expr(node->lhs)) {
                serialize_value_expr(f, vm, ctx, node->rhs, node_prec + 1);
            } else if (is_noop_expr(node->rhs)) {
                serialize_expr(f, vm, ctx, node->lhs, node_prec);
            } else {
                if (opaque_bitfield_assign(node->lhs)) // value is discarded
                    serialize_opaque_bitfield_write(f, vm, ctx, node->lhs,
                                                    true);
                else
                    serialize_expr(f, vm, ctx, node->lhs, node_prec);
                fprintf(f, " , ");
                serialize_value_expr(f, vm, ctx, node->rhs, node_prec + 1);
            }
            break;

        case ND_NEG:
        case ND_NOT:
        case ND_BITNOT:
        case ND_ADDR:
        case ND_DEREF: {
            // An anonymous member has no name to take the address of.
            if (node->kind == ND_ADDR && node->lhs &&
                node->lhs->kind == ND_MEMBER && node->lhs->member &&
                !node->lhs->member->name) {
                Node outer = {.kind = ND_ADDR,
                              .tok  = node->tok,
                              .lhs  = node->lhs->lhs,
                              .ty   = pointer_to(vm, node->lhs->lhs->ty)};
                fprintf(f, "((void *)((char *)");
                serialize_expr(f, vm, ctx, &outer, node_prec);
                fprintf(f, " + %d))", node->lhs->member->offset);
                break;
            }
            // & never distributes over a comma chain -- C's comma
            // operator yields an rvalue even when its last operand is an
            // lvalue, so the naive spelling of `&(struct P){30, 12}`
            // (a block-scope compound literal lowers to
            // ND_ADDR(ND_COMMA(memzero+assigns..., hidden temp var)))
            // came out as `&(memset(...), t.x = 30, t)` and clang
            // rejected it outright ("cannot take the address of an
            // rvalue"). Re-spell with the & binding to the chain's
            // addressable tail instead: `(memset(...), t.x = 30, &t)`.
            // Same evaluation order, same resulting pointer; the VM
            // never re-parses the text, but every host compiler does.
            // followup: the addressed expression can also carry a
            // postfix shell above the chain -- `&((struct P){30, 12}).x`
            // (parenthesized literals take the ordinary postfix path, so
            // `.x`/`->x` layer MEMBER (and DEREF) nodes over the comma) --
            // which used to emit the equally-invalid `&(..., t).x`. The &
            // binds inside the chain there too, covering the whole shell:
            // `(..., &t.x)`.
            Node *addr_base = node->kind == ND_ADDR && node->lhs
                                  ? addr_comma_base(node->lhs)
                                  : NULL;
            if (node->kind == ND_ADDR && addr_base &&
                !is_noop_expr(addr_base->lhs) &&
                !is_noop_expr(addr_base->rhs) &&
                addr_comma_tail_is_lvalue(addr_base)) {
                fprintf(f, "(");
                serialize_addr_comma(f, vm, ctx, addr_base,
                                     comma_chain_tail(addr_base), node->lhs);
                fprintf(f, ")");
                break;
            }
            Node *index, *array = vm->compiler.emit_cbmc
                                      ? array_subscript(node, &index)
                                      : NULL;
            if (array) {
                serialize_expr(f, vm, ctx, array, 15);
                fprintf(f, "[");
                serialize_expr(f, vm, ctx, index, 0);
                fprintf(f, "]");
                break;
            }
            fprintf(f, "%s", get_unary_op_str(node->kind));
            // two adjacent '-' tokens re-lex as pre-decrement, so
            // `-(-5)` -- ND_NEG over ND_NEG, typically from a macro like
            // `#define abs(x) ((x) < 0 ? -(x) : (x))` expanded on -5 --
            // must keep its inner operand parenthesized; the old flat
            // spelling emitted `--5` and every host compiler read it as
            // "--5" ("expression is not assignable"). The check drills
            // through ND_CAST chains: a widening cast serializes as
            // nothing (the suppression arm below), so the nested '-'
            // can hide behind one (_Generic-selected arms are exactly
            // this shape). Only this pairing glues: `!!x`, `~~x` and
            // `**p` are ordinary token sequences, and every other prefix
            // operator's own spelling ends in a non-'-' character, so
            // all other operands keep the exact spelling they had.
            if (node->kind == ND_NEG && node->lhs) {
                Node *op = node->lhs;
                while (op->kind == ND_CAST && op->lhs)
                    op = op->lhs;
                if (op->kind == ND_NEG) {
                    fprintf(f, "(");
                    serialize_expr(f, vm, ctx, node->lhs, 2);
                    fprintf(f, ")");
                    break;
                }
            }
            serialize_expr(f, vm, ctx, node->lhs, node_prec);
            break;
        }

        case ND_CAST: {
            // include/fenv.h's FE_DFL_ENV sentinel is spelled
            // `((const fenv_t *)-1)` -- a value src/stdlib/fenv.c's wrap_fe*()
            // functions recognize and substitute the real host FE_DFL_ENV for
            // under the VM, but under a native build the literal -1 pointer reaches
            // the real host libm directly and gets dereferenced (SIGSEGV). The
            // generated C's own re-included <fenv.h> falls through to the
            // host's real header via #include_next (see that file's own
            // comment), so the bare identifier FE_DFL_ENV resolves in the
            // output -- emit it instead of the sentinel's numeric encoding.
            // The AST for a guest `FE_DFL_ENV` use is a *doubled* cast
            // (`(const fenv_t *)(const fenv_t *)-1`, once from the macro's own
            // cast and once from however the guest expression casts it again,
            // e.g. fesetenv's implicit-const-add), so peel through as many
            // nested casts-to-fenv_t-pointer as present down to the underlying
            // -1 constant, then swallow the whole outer node.
            if (node->ty && node->ty->kind == TY_PTR) {
                Node *inner = node;
                while (inner->kind == ND_CAST && inner->ty &&
                       inner->ty->kind == TY_PTR) {
                    if (!find_fenv_t_typedef(ctx, inner->ty->base))
                        break;
                    inner = inner->lhs;
                }
                // A literal -1 parses as ND_NEG(ND_NUM(1)), not a single
                // ND_NUM with val == -1 -- unwrap one more level.
                bool matched = false;
                if (inner != node) {
                    Node *lit = inner;
                    if (lit->kind == ND_NEG && lit->lhs) {
                        // The literal `1` being negated arrives wrapped in its
                        // own (implicit int-promotion) ND_CAST(s) -- peel
                        // those too before checking for ND_NUM(1).
                        Node *n = lit->lhs;
                        while (n->kind == ND_CAST && n->lhs)
                            n = n->lhs;
                        matched = n->kind == ND_NUM && n->val == 1;
                    } else {
                        matched = lit->kind == ND_NUM && lit->val == -1;
                    }
                }
                if (matched) {
                    fprintf(f, "FE_DFL_ENV");
                    break;
                }
            }
            // Suppress widening integer casts — these are always implicit in C.
            // Only emit a cast if it crosses a type category or narrows/changes
            // signedness.
            Type *dst = node->ty;
            Type *src = node->lhs ? node->lhs->ty : NULL;
            // casting TO nullptr_t is not valid C23 syntax even where
            // assignment/conversion would be -- every implicit conversion the
            // type checker inserts when nullptr meets an assignment or
            // comparison (assignment conversion, null-pointer-constant
            // equalization) serializes as an explicit cast, and
            // serialize_type() above would spell its destination through its
            // own scalar typedef-name lookup as the bundled <stddef.h>
            // name "nullptr_t". Real clang rejects every such cast outright
            // ("cannot cast an object of type 'int' to 'nullptr_t'"). The host
            // nullptr_t is typeof(nullptr) == void *, same size and
            // representation, so spelling the destination "(void *)" keeps
            // every assignment and comparison meaning-preserving while
            // compiling under any host. Scoped to cast destinations only:
            // declarations of nullptr_t objects keep their typedef name (valid
            // C23, resolves via the output's <stddef.h>).
            // A host compiler rejects a vector's conversion to a pointer, so
            // take its address instead.
            if (dst && dst->kind == TY_PTR && src && src->kind == TY_ARRAY &&
                src->is_vector) {
                fprintf(f, "((");
                serialize_type(f, ctx, dst);
                fprintf(f, ")&");
                serialize_expr(f, vm, ctx, node->lhs, 14);
                fprintf(f, ")");
                break;
            }
            if (dst && dst->kind == TY_NULLPTR_T) {
                fprintf(f, "(void *)");
                serialize_expr(f, vm, ctx, node->lhs, node_prec);
                break;
            }
            // a bare "(dst_type)float_expr" cast is UB in the *host*
            // compiler for NaN/out-of-range values, same reason cccc_f64_to_i64
            // et al exist in src/internal.h for the VM's own F2I3/F2U3 opcodes
            // -- the VM defines this conversion as saturating with
            // FE_INVALID raised, but a real host compiler is free to do
            // anything, and x86_64 clang/gcc both demonstrably do worse than
            // "anything": the common branchless double/float->uint64 lowering
            // spuriously raises FE_INVALID even for an in-range value (measured
            // directly, x86_64 only -- aarch64's FCVTZS/FCVTZU already saturate
            // correctly and never raise it, so this is a no-op there). Route
            // every real-floating -> non-floating cast through one of four
            // on-demand helpers (serialize_synth_f2i_helpers below) that are a
            // near-verbatim port of internal.h's own VM helpers, so native
            // output agrees with the VM by construction. Mirrors
            // codegen_expr.c's own opcode selection exactly: F2U3 (unsigned
            // helper) only for an unsigned 64-bit integer destination (matching
            // is_u64_int(), codegen_emit.c -- narrower unsigned destinations
            // are already correct via F2I3's signed saturation plus an ordinary
            // truncating narrow cast, which the outer "(dst_type)" below still
            // supplies), F2I3 (signed helper) for everything else except
            // TY_BOOL, whose plain cast is already a nonzero test. A
            // destination wider than 64 bits (an over-64-bit
            // _BitInt) takes a completely different VM codegen path (raw
            // bit-copy, not this numeric conversion) and is excluded here to
            // match.
            // `is_flonum` is false for TY_COMPLEX, so without the
            // explicit exclusion a `float -> _Complex` cast (the real
            // operand of a complex construction, e.g. `1.5f + 2.5f*I`)
            // wrongly routed through the integer-saturating helper and
            // truncated 1.5f to 1. A real->complex cast is not a
            // real->integer conversion; the per-part real cast inside the
            // ND_COMPLEX construction arm handles the element type.
            bool f16_src    = src && is_float16(src);
            bool f2i_native = src && dst && (is_flonum(src) || f16_src) &&
                              !is_flonum(dst) && !is_float16(dst) &&
                              dst->kind != TY_BOOL && dst->kind != TY_COMPLEX &&
                              !(dst->kind == TY_BITINT && dst->bit_width > 64);
            if (f2i_native) {
                bool u64_dst =
                    is_integer(dst) && dst->is_unsigned && dst->size == 8;
                bool        f32_src = src->kind == TY_FLOAT;
                const char *fn =
                    u64_dst ? (f32_src ? "__cccc_f2u64_f32" : "__cccc_f2u64")
                            : (f32_src ? "__cccc_f2i64_f32" : "__cccc_f2i64");
                fprintf(f, "(");
                serialize_type(f, ctx, node->ty);
                fprintf(f, ")%s(", fn);
                if (f16_src)
                    fprintf(f, "(double)");
                serialize_expr(f, vm, ctx, node->lhs, 2);
                fprintf(f, ")");
                break;
            }
            bool redundant = int_cast_is_redundant(node);
            // (item 3): a cast whose destination is a pointer to an
            // *anonymous* struct/union (no tag, no typedef name) cannot be
            // spelled in C -- serialize_type() below re-synthesizes a fresh
            // `struct {...} *` body, and C's nominal typing makes that a
            // distinct type from the field's own identically-shaped anonymous
            // struct at every assignment site (`vm->compiler.call_patches`,
            // vm.h, is exactly this: an anon-struct pointer assigned
            // realloc()'s result). Newer GCC promotes the resulting
            // -Wincompatible-pointer-types to a hard error. Every such cast is
            // an implicit conversion the type checker inserted, and the source
            // is always a pointer (a `void *` realloc/malloc return, in
            // practice) that converts implicitly with no cast at all -- emit
            // the operand bare. Guarded on src being a pointer so a genuine
            // integer->pointer reinterpret still prints its cast (however
            // unspellable the target); dropping it there is no worse than the
            // broken cast, but the pointer case is the only one that actually
            // occurs.
            bool anon_agg_ptr_cast = dst && dst->kind == TY_PTR && src &&
                                     src->kind == TY_PTR &&
                                     type_needs_anon_aggregate(ctx, dst);
            // The null pointer constant (a `{0}` initializer's per-member
            // store) has the same problem: `(struct {...} *)0` is a fresh
            // anonymous type, so spell it as the type-neutral `(void *)0`.
            bool anon_agg_null_cast = dst && dst->kind == TY_PTR &&
                                      expr_is_zero_constant(node->lhs) &&
                                      type_needs_anon_aggregate(ctx, dst);
            if (anon_agg_null_cast) {
                fprintf(f, "((void *)0)");
            } else if (redundant || anon_agg_ptr_cast) {
                serialize_expr(f, vm, ctx, node->lhs, parent_prec);
            } else {
                fprintf(f, "(");
                // a pointer-typed scalar typedef reached only through
                // a DERIVED pointer-to-it (e.g. `pthread_t *`, the type
                // pthread_create()'s first arg coerces to) used to always
                // fully decompose here -- serialize_type()/serialize_type_
                // decl() recurse straight into ty->base with no alias
                // lookup at this level, so only a cast to the *scalar*
                // typedef itself (`(pthread_t)x`) ever spelled its alias;
                // a cast to `pthread_t *` printed the fully-decomposed
                // structural spelling ("void **") instead. Harmless when
                // the aliased and canonical spellings denote the same real
                // host type (e.g. macOS's own pthread_t is a real pointer),
                // but a hard "incompatible pointer type" error when they
                // don't -- glibc's pthread_t is `unsigned long int`, so the
                // decomposed "void **" cast rejected the real `pthread_t *`
                // parameter type from the host's own #include_next'd
                // <pthread.h> outright. Scoped narrowly to this one
                // cast-expression site (not a general serialize_type_decl()
                // fix): a from_include pointer typedef's own real
                // declaration is always already visible here (the host's
                // #include_next runs before any guest declaration), so
                // there is no forward-reference hazard the way a plain
                // struct/user typedef's own declarator position would have
                // (verified against tests/test_minilua.c's own
                // `lua_CFunction`, whose typedef line is only emitted late
                // in ctx->typedefs' own pass -- an early cast to it here
                // would need a typedef this file hasn't printed yet).
                TypeName *ptr_alias =
                    dst && dst->kind == TY_PTR && dst->base
                        ? find_typedef_name_exact(ctx, dst->base)
                        : NULL;
                // <setjmp.h> is never replayed, so `jmp_buf` has no host
                // declaration to name.
                if (ptr_alias && ptr_alias->from_include &&
                    !path_basename_is(ptr_alias->file_path, "setjmp.h"))
                    fprintf(f, "%.*s *", ptr_alias->name_len, ptr_alias->name);
                else if (dst && dst->is_atomic && dst->kind == TY_PTR)
                    // clang crashes on a cast to an _Atomic pointer.
                    serialize_type(f, ctx, (Type *)atomic_value(dst));
                else if (dst && dst->is_atomic && dst->kind != TY_PTR) {
                    // The value of a cast is an rvalue; clang keeps the
                    // _Atomic on `(_Atomic T)e` and then rejects
                    // `load != (_Atomic T)e`.
                    Type *plain = respelled_type(vm, dst);
                    clear_atomic(plain);
                    serialize_type(f, ctx, plain);
                } else
                    serialize_type(f, ctx, node->ty);
                fprintf(f, ")");
                serialize_expr(f, vm, ctx, node->lhs, node_prec);
            }
            break;
        }

        case ND_COND:
            // a wide-_BitInt cond can't appear bare in `?:` -- see
            // serialize_wide_bitint_truth's own comment.
            //
            // Precedence of the three operands is NOT 0. In C's grammar the
            // condition is a logical-OR-expression and the else-branch a
            // conditional-expression, so a comma or assignment expression in
            // either position must be parenthesized -- `a ? b : (c, d)` and
            // `(a = b) ? c : d`. Passing 0 (as the middle operand, a full
            // `expression`, legitimately may) dropped the parens the bundled
            // <assert.h> macro relies on: `((expr) ? (void)0 : (puts(...),
            // abort()))` serialized as `expr ? (void)0 : puts(...) , abort()`,
            // which re-parses as `(expr ? (void)0 : puts(...)) , abort()` --
            // abort unconditionally. (Found via self-hosting spike:
            // every assert() in the compiled compiler fired on the first
            // hashmap rehash.) get_precedence(ND_COND) forces parens on
            // anything looser than `?:` itself (comma, assignment) while
            // leaving a right-associated nested ternary in the else-branch
            // bare; +1 additionally parenthesizes a nested ternary sitting in
            // the condition.
            if (!serialize_wide_bitint_truth(f, vm, ctx, node_ctl(node)->cond))
                serialize_expr(f, vm, ctx, node_ctl(node)->cond,
                               get_precedence(ND_COND) + 1);
            fprintf(f, " ? ");
            serialize_value_expr(f, vm, ctx, node_ctl(node)->then, 0);
            fprintf(f, " : ");
            serialize_value_expr(f, vm, ctx, node_ctl(node)->els,
                                 get_precedence(ND_COND));
            break;

        case ND_FUNCALL:
            // __builtin_pc_function_name / __builtin_pc_source_location
            // lower to a call into a VM-only FFI shim (__cccc_pc_to_name /
            // __cccc_pc_to_source, cc_load_symbolize_runtime, debugger.c) whose
            // argument is a VM bytecode offset. Neither the shim nor the symbol
            // table it reads exists natively, so there is nothing to lower to
            // -- reject here rather than emit a call the host compiler rejects
            // by its internal name. Deliberately not rejected at parse time
            // (primary(), parse.c): under --lowered only *generated* code is
            // serialized, and a __builtin_pc_* call in VM-only code is legal
            // there.
            if (node->lhs && node->lhs->kind == ND_VAR && node->lhs->var) {
                const char *pc_builtin = NULL;
                if (vm->compiler.builtin_pc_to_name &&
                    node->lhs->var == vm->compiler.builtin_pc_to_name)
                    pc_builtin = "__builtin_pc_function_name";
                else if (vm->compiler.builtin_pc_to_source &&
                         node->lhs->var == vm->compiler.builtin_pc_to_source)
                    pc_builtin = "__builtin_pc_source_location";
                if (pc_builtin) {
                    serialize_fail(vm, node->tok, "%s cannot be serialized to "
                                   "C: it resolves a VM bytecode offset via the "
                                   "VM's symbol table, which does not exist "
                                   "natively", pc_builtin);
                }
            }
            // <pthread.h>'s cleanup macros, back as the host's own.
            if (node->lhs && node->lhs->kind == ND_VAR && node->lhs->var &&
                node->lhs->var->is_function && node->args &&
                !strncmp(node->lhs->var->name, "__cccc_cleanup_", 15)) {
                bool push = node->args->next;
                fprintf(f, push ? "pthread_cleanup_push((" : "pthread_cleanup_pop((");
                serialize_expr(f, vm, ctx, node->args, 2);
                if (push) {
                    fprintf(f, "), (");
                    serialize_expr(f, vm, ctx, node->args->next, 2);
                }
                fprintf(f, "))");
                break;
            }
            // __builtin_alloca_with_align shares builtin_alloca's Obj; the
            // second argument tells the two apart.
            if (node->lhs && node->lhs->kind == ND_VAR && node->lhs->var &&
                node->lhs->var->is_builtin_alloca && node->args->next) {
                fprintf(f, "__builtin_alloca_with_align(");
                serialize_expr(f, vm, ctx, node->args, 2);
                fprintf(f, ", ");
                serialize_expr(f, vm, ctx, node->args->next, 2);
                fprintf(f, ")");
                break;
            }
            // setjmp/longjmp/_setjmp/_longjmp all print as calls
            // to exactly `_setjmp`/`_longjmp` -- real, plain `extern`-declared
            // functions on every supported host (unlike plain `setjmp`, a
            // macro on glibc) -- with the env argument cast to `(void *)`
            // rather than the implicit `long *` these builtins' VM-side
            // parameter type would otherwise print (parse_decl.c). See
            // serialize_synth_setjmp_decls()'s own comment (this file) for why:
            // it declares exactly these two names, and never replays the
            // captured `#include <setjmp.h>` line, so nothing else may spell
            // the callee any other way here.
            if (node->lhs && node->lhs->kind == ND_VAR && node->lhs->var &&
                (obj_is_reserved_builtin(node->lhs->var, "setjmp") ||
                 obj_is_reserved_builtin(node->lhs->var, "longjmp") ||
                 obj_is_reserved_builtin(node->lhs->var, "_setjmp") ||
                 obj_is_reserved_builtin(node->lhs->var, "_longjmp"))) {
                bool is_longjmp =
                    obj_is_reserved_builtin(node->lhs->var, "longjmp") ||
                    obj_is_reserved_builtin(node->lhs->var, "_longjmp");
                fprintf(f, is_longjmp ? "_longjmp(" : "_setjmp(");
                Node *arg = node->args;
                if (arg) {
                    Node *env = arg;
                    while (env->kind == ND_CAST && env->lhs)
                        env = env->lhs;
                    fprintf(f, "(void *)");
                    serialize_expr(f, vm, ctx, env, node_prec);
                    arg = arg->next;
                }
                for (; arg; arg = arg->next) {
                    fprintf(f, ", ");
                    serialize_expr(f, vm, ctx, arg, 2);
                }
                fprintf(f, ")");
                break;
            }
            // any argument whose type is CCCC's own struct va_list must
            // arrive at the callee as an independent copy, never the caller's
            // own storage. A struct/union-by-value argument is passed here by
            // the caller's own address, so *any* callee that
            // itself calls va_arg on the parameter -- a CCCC-emitted callee
            // (which also gets its own copy via shim, so a second copy
            // here is redundant but harmless) or, the case this fixes, a host
            // libc v*-family function (vprintf/vsnprintf/vsscanf/vsyslog/...,
            // which has no CCCC-emitted prologue to shim into and, on glibc,
            // has its own array-typed va_list that decays to a pointer in
            // parameter position, C17 6.7.6.3p7) -- would otherwise silently
            // advance the *caller's* va_list. Deliberately not narrowed to
            // "callee has no body" (host libc only): a call through a function
            // pointer would slip past that predicate and still alias on glibc,
            // and widening it costs nothing here. Wraps the whole call
            // (including static-link injection just below, so a
            // nested-function callee stays correct too) in a statement
            // expression that declares one va_copy'd local per such argument
            // and substitutes it in the argument list below; no va_end on the
            // copy, mirroring own reasoning (verified there that
            // va_end expands to nothing observable for either va_list
            // representation this project targets).
            bool has_va_list_arg = false;
            for (Node *va_arg_scan = node->args; va_arg_scan;
                 va_arg_scan       = va_arg_scan->next) {
                if (type_is_cccc_va_list(va_arg_scan->ty)) {
                    has_va_list_arg = true;
                    break;
                }
            }
            char va_fwd_names[8][32];
            if (has_va_list_arg) {
                fprintf(f, "__extension__ ({ ");
                int va_fwd_idx = 0;
                for (Node *arg = node->args; arg;
                     arg       = arg->next, va_fwd_idx++) {
                    if (va_fwd_idx >= 8 || !type_is_cccc_va_list(arg->ty))
                        continue;
                    snprintf(va_fwd_names[va_fwd_idx],
                             sizeof va_fwd_names[va_fwd_idx],
                             "__cccc_va_fwd_%d", ctx->va_fwd_seq++);
                    fprintf(f, "va_list %s; va_copy(%s, ",
                            va_fwd_names[va_fwd_idx], va_fwd_names[va_fwd_idx]);
                    serialize_expr(f, vm, ctx, arg, 2);
                    fprintf(f, "); ");
                }
            }
            if (unprototyped_call_mismatch(vm, node)) {
                fprintf(f, "((");
                serialize_type(f, ctx, node->func_ty->return_ty);
                fprintf(f, " (*)(");
                for (Node *arg = node->args; arg; arg = arg->next) {
                    serialize_type(f, ctx, unprototyped_arg_type(vm, arg->ty));
                    if (arg->next)
                        fprintf(f, ", ");
                }
                if (!node->args)
                    fprintf(f, "void");
                fprintf(f, "))");
                serialize_expr(f, vm, ctx, node->lhs, get_precedence(ND_CAST));
                fprintf(f, ")(");
            } else {
                serialize_expr(f, vm, ctx, node->lhs, node_prec);
                fprintf(f, "(");
            }
            // a direct call to a nested function needs its hidden
            // __static_link argument supplied explicitly -- the parser already
            // gave the callee's own signature a leading `void *__static_link`
            // parameter (parse_decl.c), but nothing else ever passed it.
            // Mirrors codegen_expr.c's calling_nested value selection exactly:
            // calling one's own direct child passes that child's own env
            // (declared as
            // `__cccc_nenv` at the top of the function currently being
            // serialized, ctx->current_fn -- see serialize_function); calling a
            // sibling or an ancestor's nested function (only reachable from
            // inside that ancestor's own nest, so ctx->current_fn must itself
            // be nested) chases ->__up via nested_env_ptr_expr().
            // serialize_nested_ preamble() has already rejected, at compile
            // time, every reference to a nested function that ISN'T a direct
            // callee, so `node->lhs` here is guaranteed to be exactly this
            // shape whenever the check below matches.
            if (node->lhs && node->lhs->kind == ND_VAR && node->lhs->var &&
                node->lhs->var->is_function && node->lhs->var->is_nested &&
                !node->lhs->var->is_block) {
                serialize_nested_env_arg(f, vm, ctx, node->lhs->var);
                if (node->args)
                    fprintf(f, ", ");
            }
            {
                int va_fwd_idx = 0;
                for (Node *arg = node->args; arg;
                     arg       = arg->next, va_fwd_idx++) {
                    //(b): a comma-expression argument (e.g. from a macro
                    // like ivalue(r) that expands to one) must stay
                    // parenthesized here -- the comma is the argument separator
                    // in this context, so an unparenthesized ND_COMMA silently
                    // splits into extra arguments
                    // ("too many arguments to function call"). parent_prec 2 is
                    // above get_precedence(ND_COMMA)'s 1 but below every other
                    // node kind's precedence, so only a bare top-level comma
                    // gets wrapped.
                    //
                    // a va_list-typed argument prints the va_copy'd
                    // local declared just above instead of re-serializing the
                    // original expression -- both for correctness (the callee
                    // must see the copy, not the caller's own storage) and to
                    // avoid evaluating a (rare, but legal) side-effecting
                    // va_list expression twice.
                    if (va_fwd_idx < 8 && has_va_list_arg &&
                        type_is_cccc_va_list(arg->ty))
                        fprintf(f, "%s", va_fwd_names[va_fwd_idx]);
                    else
                        serialize_value_expr(f, vm, ctx, arg, 2);
                    if (arg->next)
                        fprintf(f, ", ");
                }
            }
            fprintf(f, ")");
            if (has_va_list_arg)
                fprintf(f, "; })");
            break;

        case ND_MEMBER:
            serialize_expr(f, vm, ctx, node->lhs, node_prec);
            if (node->member && node->member->name)
                fprintf(f, ".%.*s", node->member->name->len,
                        node->member->name->loc);
            else if (!node->member)
                // Genuinely unresolved -- distinct from the anonymous-member
                // case below, which is a normal, valid access.
                fprintf(f, "./* unknown */");
            // else: node->member is an anonymous struct/union member (its
            // C11 6.7.2.1p13 members are promoted into the enclosing
            // aggregate's namespace) -- an intermediate link in a cc_member_ref()
            // chain like `x.a` through `struct { struct { int a; }; } x`.
            // It has no spelling of its own and is transparent in C, so it
            // must serialize to nothing rather than the placeholder comment
            // that used to sit here -- that produced `s./* unknown */.i`,
            // which the host compiler rejects outright.
            break;

        case ND_STMT_EXPR: {
            Node       *fobj, *fval;
            long long   scale;
            const char *fetch =
                atomic_fetch_builtin(vm, node, &fobj, &fval, &scale);
            if (fetch) {
                serialize_atomic_fetch(f, vm, ctx, node, fetch, fobj, fval,
                                       scale);
                break;
            }
            fprintf(f, "({\n");
            for (Node *s = node->body; s; s = s->next)
                serialize_stmt_list_item(f, vm, ctx, s, 1);
            fprintf(f, "})");
            break;
        }

        case ND_MEMZERO:
            if (node->var && node->var->is_block_var)
                // a __block local's slot holds the heap box *pointer*
                // (see serialize_function's hoist loop), not the storage
                // itself -- &name/sizeof(name) would zero the 8-byte pointer
                // slot instead of the real storage. Mirrors codegen's own
                // is_block_var arm on ND_MEMZERO (codegen.c), the same arm
                // TY_VLA case was modelled on.
                fprintf(f, "__builtin_memset(%s, 0, sizeof(*%s))",
                        node->var->name, node->var->name);
            else if (node->var)
                fprintf(f, "__builtin_memset(&%s, 0, sizeof(%s))",
                        node->var->name, node->var->name);
            else
                fprintf(f, "/* memzero */");
            break;

        case ND_NULL_EXPR:
            // Empty expression
            break;

        case ND_VA_NAMED_COUNT:
            error_tok(vm, node->tok,
                      "internal error: va_start expansion reached the "
                      "serializer");
            break;

        case ND_FRAME_ADDR:
            // The parser rejects any level but 0, so there is nothing to carry.
            fprintf(f, "__builtin_frame_address(0)");
            break;

        case ND_RETURN_ADDR:
            // The *value* diverges by design: under the VM this is a bytecode
            // pc cast to void*, natively it is a real host return address. Both
            // are "the return address n frames up" in their own runtime, which
            // is the most faithful mapping available -- see native.md.
            fprintf(f, "__builtin_return_address(%lld)", (long long)node->val);
            break;

        case ND_UNREACHABLE:
            // __builtin_unreachable and __builtin_trap both lower to the same
            // BTRAP opcode, so the VM traps for both and the original
            // spelling is not recoverable here. __builtin_trap()
            // is the emission that matches that behaviour;
            // __builtin_unreachable() would be UB natively and the optimizer
            // would delete the path.
            fprintf(f, "__builtin_trap()");
            break;

        case ND_BITOP: {
            // val = (op << 8) | width. popcount/parity encode width 0 (see
            // parse.c), so the `ll` variant has to come from the argument's own
            // type -- emitting __builtin_popcount for a 64-bit argument would
            // compile cleanly and silently truncate.
            int  op    = (int)(node->val >> 8);
            int  width = (int)(node->val & 0xff);
            bool wide  = node->lhs && node->lhs->ty && node->lhs->ty->size == 8;
            const char *name;
            switch (op) {
                case 0:
                    name = (width == 64) ? "__builtin_clzll" : "__builtin_clz";
                    break;
                case 1:
                    name = (width == 64) ? "__builtin_ctzll" : "__builtin_ctz";
                    break;
                case 2:
                    name = wide ? "__builtin_popcountll" : "__builtin_popcount";
                    break;
                case 3:
                    name = wide ? "__builtin_parityll" : "__builtin_parity";
                    break;
                case 4:
                    name = (width == 64) ? "__builtin_ffsll" : "__builtin_ffs";
                    break;
                default:
                    // bswap: `width` is the byte count, not a bit width.
                    name = (width == 2)   ? "__builtin_bswap16"
                           : (width == 4) ? "__builtin_bswap32"
                                          : "__builtin_bswap64";
                    break;
            }
            fprintf(f, "%s(", name);
            serialize_expr(f, vm, ctx, node->lhs, 0);
            fprintf(f, ")");
            break;
        }

        case ND_VLA_PTR:
            // `v` decayed to `v` -- serialize_stmt_list_item/the
            // ND_EXPR_STMT case above already replace this node's only
            // constructor site (the `v = alloca(...)` assignment, parse.c) with
            // a real declaration, so this is a defensive fallback for any other
            // use of the variable (e.g. `v[0]` decays through ND_ADD, which
            // reaches here via node->lhs). `v` is now a genuine C array/VLA
            // local, so referencing its name is correct in both lvalue and
            // rvalue position.
            fprintf(f, "%s", node->var ? node->var->name : "/* unknown_vla */");
            break;

        case ND_OVERFLOW_ARITH: {
            // val: 0=add 1=sub 2=mul (parse.c); lhs/rhs are the operands,
            // cas_addr the result pointer -- this maps directly onto the same
            // three GCC/clang builtins the parser accepted, both of which
            // support this signature natively.
            static const char *names[] = {
                "__builtin_add_overflow",
                "__builtin_sub_overflow",
                "__builtin_mul_overflow",
            };
            if (cc_overflow_is_call(node)) {
                Type *to = node_atom(node)->cas_addr->ty->base;
                fprintf(f, "__cccc_native_overflow(%d, ", (int)node->val);
                Node *operands[] = {node->lhs, node->rhs};
                for (int i = 0; i < 2; i++) {
                    fprintf(f, "(unsigned __int128)(");
                    serialize_expr(f, vm, ctx, operands[i], 0);
                    fprintf(f, "), %d, ", !operands[i]->ty->is_unsigned);
                }
                fprintf(f, "(void *)(");
                serialize_expr(f, vm, ctx, node_atom(node)->cas_addr, 0);
                fprintf(f, "), %d, %d, %d)", to->size, cc_int_width(to),
                        to->is_unsigned);
                break;
            }
            const char *name = (node->val >= 0 && node->val <= 2)
                                   ? names[node->val]
                                   : "__builtin_add_overflow";
            //(b): every comma below is a real argument separator to a
            // fixed-arity builtin, same comma-in-arg-position hazard as
            // ND_FUNCALL.
            fprintf(f, "%s(", name);
            serialize_expr(f, vm, ctx, node->lhs, 2);
            fprintf(f, ", ");
            serialize_expr(f, vm, ctx, node->rhs, 2);
            fprintf(f, ", ");
            serialize_expr(f, vm, ctx, node_atom(node)->cas_addr, 2);
            fprintf(f, ")");
            break;
        }

        case ND_DYNOBJ_SIZE:
            fprintf(f, "__builtin_dynamic_object_size(");
            //(b): see ND_OVERFLOW_ARITH above.
            serialize_expr(f, vm, ctx, node->lhs, 2);
            fprintf(f, ", %lld)", (long long)node->val);
            break;

        case ND_FENCE: {
            // atomic_thread_fence/atomic_signal_fence. Unlike every
            // other atomic operation in this file, `order` is NOT discarded
            // in favour of a fixed __ATOMIC_SEQ_CST: a fence with no order
            // does nothing at all, where seq_cst elsewhere is merely
            // stronger than whatever was requested. A constant order prints
            // as its symbolic __ATOMIC_* name for readable output; anything
            // else (order is a function parameter, computed value, etc. --
            // C11 specifies these as ordinary functions, so a non-constant
            // order is conforming) is serialized verbatim, since GCC/Clang's
            // __atomic_*_fence builtins accept a runtime int just as readily.
            fprintf(f, node->val ? "__atomic_signal_fence("
                                 : "__atomic_thread_fence(");
            const char *name = node->lhs->kind == ND_NUM
                                   ? atomic_order_name(node->lhs->val)
                                   : NULL;
            if (name)
                fprintf(f, "%s", name);
            else
                serialize_expr(f, vm, ctx, node->lhs, 2);
            fprintf(f, ")");
            break;
        }

        case ND_ALOAD:
            if (atomic_serializable_pointee(node->lhs)) {
                fprintf(f, "__atomic_load_n(");
                // strip _Atomic from the operand's static type.
                serialize_atomic_addr(f, vm, ctx, node->lhs);
                fprintf(f, ", %s)", atomic_mo_name(node->atomic_mo, 0));
            } else {
                serialize_atomic_object_load(f, vm, ctx, node);
            }
            break;

        case ND_ASTORE:
            // An atomic store in *expression* position has to yield the stored
            // value (codegen gives it C assignment semantics) but
            // __atomic_store_n returns void, so the value is threaded through a
            // statement expression rather than evaluating the operand twice.
            // The common statement-position case is handled in serialize_stmt
            // and emits the plain call.
            if (atomic_serializable_pointee(node->lhs)) {
                fprintf(f, "__extension__ ({ __typeof__(*(");
                serialize_expr(f, vm, ctx, node->lhs, 0);
                fprintf(f, ")) __cccc_astore_v = (");
                serialize_expr(f, vm, ctx, node->rhs, 0);
                fprintf(f, "); __atomic_store_n(");
                // strip _Atomic from the operand's static type.
                serialize_atomic_addr(f, vm, ctx, node->lhs);
                fprintf(f, ", __cccc_astore_v, %s); __cccc_astore_v; })",
                        atomic_mo_name(node->atomic_mo, 1));
            } else {
                serialize_atomic_object_store(f, vm, ctx, node);
            }
            break;

        case ND_EXCH:
            if (!atomic_serializable_pointee(node->lhs)) {
                serialize_atomic_object_exchange(f, vm, ctx, node);
                break;
            }
            fprintf(f, "__atomic_exchange_n(");
            // strip _Atomic from the operand's static type.
            serialize_atomic_addr(f, vm, ctx, node->lhs);
            fprintf(f, ", ");
            serialize_expr(f, vm, ctx, node->rhs, 2);
            fprintf(f, ", %s)", atomic_mo_name(node->atomic_mo, 2));
            break;

        case ND_CAS: {
            if (!atomic_serializable_pointee(node_atom(node)->cas_addr)) {
                serialize_atomic_object_cas(f, vm, ctx, node);
                break;
            }
            // (obj, *expected, desired) -> bool, matching codegen's ACAS
            // contract: cas_old is a *pointer* to the expected value, as
            // __atomic_compare_ exchange_n also takes.
            fprintf(f, "__atomic_compare_exchange_n(");
            // strip _Atomic from both pointer operands' static types
            // (the address, and the pointer to the expected value -- the
            // builtin wants both to point at unqualified objects).
            serialize_atomic_addr(f, vm, ctx, node_atom(node)->cas_addr);
            fprintf(f, ", ");
            serialize_atomic_addr(f, vm, ctx, node_atom(node)->cas_old);
            fprintf(f, ", ");
            serialize_expr(f, vm, ctx, node_atom(node)->cas_new, 2);
            const char *succ, *fail;
            atomic_cas_mo_names(node, &succ, &fail);
            fprintf(f, ", %d, %s, %s)", node->atomic_weak ? 1 : 0, succ, fail);
            break;
        }

        case ND_LABEL_VAL:
            // [GNU] labels-as-values. node->label is the source identifier, the
            // same one ND_LABEL/ND_GOTO already serialize.
            fprintf(f, "&&%s",
                    node_ctl(node)->label ? node_ctl(node)->label
                                          : "/* unknown label */");
            break;

        case ND_VECTOR_OP:
            serialize_vector_op(f, vm, ctx, node);
            break;

        case ND_COMPLEX: {
            // val: 0 = construct from (real, imag), 1 = creal, 2 = cimag,
            // 3 = conj. The f/l suffix follows the element float type.
            Type *elem = node->ty;
            if (elem && elem->kind == TY_COMPLEX && elem->base)
                elem = elem->base;
            const char *suffix = !elem                        ? ""
                                 : (elem->kind == TY_FLOAT)   ? "f"
                                 : (elem->kind == TY_LDOUBLE) ? "l"
                                                              : "";
            if (node->val == 0) {
                // __builtin_complex requires both operands to have the same
                // real floating type, so each is cast to the element type
                // explicitly.
                fprintf(f, "__builtin_complex((");
                serialize_type(f, ctx, elem);
                fprintf(f, ")(");
                serialize_expr(f, vm, ctx, node->lhs, 0);
                fprintf(f, "), (");
                serialize_type(f, ctx, elem);
                fprintf(f, ")(");
                serialize_expr(f, vm, ctx, node->rhs, 0);
                fprintf(f, "))");
            } else {
                const char *name = (node->val == 1)   ? "creal"
                                   : (node->val == 2) ? "cimag"
                                                      : "conj";
                fprintf(f, "__builtin_%s%s(", name, suffix);
                //(b): single-argument builtin -- a bare top-level comma
                // in the operand would still misparse as an extra argument.
                serialize_expr(f, vm, ctx, node->lhs, 2);
                fprintf(f, ")");
            }
            break;
        }

        case ND_BLOCK_LITERAL: {
            // default lowering -- lift + explicit env struct
            // (serialize_block_preamble, block_capture_index). The env struct
            // instance lives in node->block_desc_var, an existing local on the
            // *enclosing* function's frame (block_literal(), parse.c) --
            // exactly matching the VM's own per-invocation stack descriptor
            // (ND_BLOCK_LITERAL, codegen.c), so lifetime semantics carry over
            // unchanged. Building it as a comma expression writes into that
            // named local (rather than a temporary), which is what keeps the
            // block value's address stable for the rest of the enclosing
            // scope.
            Obj        *block_fn = node_misc(node)->block_fn;
            const char *env = block_fn ? find_block_env(ctx, block_fn) : NULL;
            if (!node_misc(node)->block_desc_var || !block_fn || !env) {
                //c: this used to fall back to the same
                // "/* unsupported expr kind N */" comment as the generic
                // default: arm below -- a silent drop inside a *handled* case,
                // in the newest code in this file. block_desc_var/block_fn/env
                // are all set unconditionally by block_literal() (parse.c) and
                // serialize_block_preamble()'s registration pass before this
                // function ever runs, so reaching here means one of those
                // invariants was violated upstream; fail loudly instead of
                // emitting a null expression.
                serialize_fail(vm, node->tok, "internal error: block literal is "
                               "missing its descriptor local, function, or env "
                               "struct at serialization time");
                break;
            }
            if (!ctx->current_fn) {
                // A block literal's descriptor is a *local* -- there is no
                // enclosing frame to hold one at file scope.
                serialize_fail(vm, node->tok, "a block literal cannot be "
                               "serialized at file scope (its descriptor needs "
                               "an enclosing function's frame)");
            }

            const char *desc = node_misc(node)->block_desc_var->name;
            fprintf(f,
                    "(%s.__invoke = (void *)%s, %s.__size = (long)sizeof(%s)",
                    desc, block_fn->name, desc, desc);
            for (int i = 0; i < node_misc(node)->num_block_captures; i++) {
                Obj *cap = node_misc(node)->block_captures[i];
                // a by-value capture whose type is an array (accepted by
                // the parser like clang rejects but this compiler doesn't --
                // collect_captures_in_node has no guard) can't use plain `=` --
                // C forbids array assignment, nor can a struct with a const
                // member. The env struct field is declared with the real type
                // (serialize_block_preamble), so copy through __builtin_memcpy
                // instead; every other capture kind keeps plain `=`.
                bool is_array_cap =
                    !cap->is_block_var && cap->ty->kind == TY_ARRAY &&
                    !cap->ty->is_vector;
                bool copies_const = !cap->is_block_var &&
                                    is_struct_or_union(cap->ty) &&
                                    cc_has_const_member(cap->ty);
                if (is_array_cap || copies_const)
                    fprintf(f, ", __builtin_memcpy(%s%s.__cap%d, %s",
                            copies_const ? "&" : "", desc, i,
                            copies_const ? "&" : "");
                else
                    fprintf(f, ", %s.__cap%d = %s", desc, i,
                            cap->ty->kind == TY_VLA && !cap->is_block_var
                                ? "(void *)"
                                : "");

                // Mirrors codegen's ND_BLOCK_LITERAL capture-copy loop
                // (codegen.c) exactly, three sources in the same order:
                int enc_idx = (ctx->current_fn->is_block)
                                  ? block_capture_index(ctx->current_fn, cap)
                                  : -1;
                const char *enc_env =
                    enc_idx >= 0 ? find_block_env(ctx, ctx->current_fn) : NULL;
                // capture owned by an ancestor of the enclosing
                // *nested function* itself (not by the enclosing block) --
                // registered as an upvar of the real owner by
                // collect_nested_refs()'s ND_BLOCK_LITERAL arm. Read it back
                // through the same env chase an ordinary nested-function
                // upvar reference uses (nested_env_ptr_expr), one
                // dereference either way -- for an is_block_var capture that
                // yields the shared box pointer (copied verbatim, same as
                // the enc_idx branch above); for a plain capture it yields
                // the value itself.
                Obj *anc_owner   = NULL;
                Obj *block_owner = NULL;
                if (enc_idx < 0 && cap->is_local &&
                    ctx->current_fn->is_nested && !ctx->current_fn->is_block &&
                    !nested_var_is_own(ctx->current_fn, cap)) {
                    for (Obj *anc = obj_fn(ctx->current_fn)->parent_fn; anc;
                         anc      = obj_fn(anc)->parent_fn) {
                        if (nested_var_is_own(anc, cap)) {
                            anc_owner = anc;
                            break;
                        }
                        // A block ancestor already captured it into its
                        // descriptor; the chase ends there.
                        if (anc->is_block) {
                            block_owner = anc;
                            break;
                        }
                    }
                }
                int block_idx =
                    block_owner ? block_capture_index(block_owner, cap) : -1;
                int anc_idx = -1;
                if (anc_owner) {
                    for (int i = 0; i < ctx->nested_envs_len; i++)
                        if (ctx->nested_envs[i].owner_fn == anc_owner) {
                            for (int j = 0; j < ctx->nested_envs[i].upvars_len;
                                 j++)
                                if (ctx->nested_envs[i].upvars[j] == cap) {
                                    anc_idx = j;
                                    break;
                                }
                            break;
                        }
                }
                if (enc_idx >= 0 && enc_env) {
                    // Transitive capture: read from the enclosing block's own
                    // descriptor via __static_link. Exactly one dereference
                    // either way -- for an is_block_var capture the parent's
                    // field already holds the box pointer (copied verbatim
                    // below); for a plain capture the parent's field holds the
                    // value itself.
                    fprintf(f, "((%s *)__static_link)->__cap%d", enc_env,
                            enc_idx);
                } else if (block_idx >= 0) {
                    fprintf(f, "%s->__cap%d",
                            block_ancestor_desc_ptr_expr(
                                vm, ctx, ctx->current_fn, block_owner),
                            block_idx);
                } else if (anc_owner && anc_idx >= 0) {
                    char *env_ptr = nested_env_ptr_expr(
                        vm, ctx, ctx->current_fn, anc_owner);
                    if (nested_upvar_is_untyped(cap))
                        serialize_untyped_upvar(f, vm, ctx, cap, env_ptr,
                                                anc_idx);
                    else
                        fprintf(f, "(*%s->__uv%d)", env_ptr, anc_idx);
                } else if (cap->is_block_var) {
                    // Direct __block local in the enclosing stack: copy its box
                    // pointer verbatim -- the new field is T*, matching it.
                    fprintf(f, "%s", cap->name);
                } else {
                    // Ordinary local or global: copy its value.
                    fprintf(f, "%s", cap->name);
                }
                if (is_array_cap || copies_const)
                    fprintf(f, ", sizeof(%s.__cap%d))", desc, i);
            }
            fprintf(f, ", (struct __cccc_block *)&%s)", desc);
            break;
        }

        case ND_BLOCK_CALL: {
            // GNU statement expression -- the descriptor pointer is
            // needed twice (loaded from ->__invoke, then passed again as the
            // static link), and evaluating node->lhs a second time would be
            // wrong for a non-idempotent expression (e.g. a block-returning
            // function call as the callee). gcc and clang both accept
            // statement expressions, and this file's output is already
            // GNU-flavoured (__builtin_memset/__builtin_memcpy elsewhere,
            // ND_STMT_EXPR itself above).
            fprintf(f, "({ struct __cccc_block *__cccc_blk = (struct "
                       "__cccc_block *)(");
            serialize_expr(f, vm, ctx, node->lhs, 0);
            fprintf(f, "); ((");
            serialize_type(f, ctx, node->ty);
            fprintf(f, " (*)(void *");
            Type *block_ty =
                (node->lhs && node->lhs->ty && node->lhs->ty->kind == TY_BLOCK)
                    ? node->lhs->ty
                    : NULL;
            // An unprototyped block type has no params; the cast takes the
            // call's promoted argument types instead (a `, ...` cast would use
            // the variadic convention). A prototyped variadic block keeps its
            // `...` so the host passes the tail the variadic way.
            if (block_ty && block_ty->is_unprototyped) {
                for (Node *arg = node->args; arg; arg = arg->next) {
                    fprintf(f, ", ");
                    serialize_type(f, ctx, unprototyped_arg_type(vm, arg->ty));
                }
            } else {
                for (Type *p = block_ty ? block_ty->params : NULL; p;
                     p       = p->next) {
                    fprintf(f, ", ");
                    serialize_type(f, ctx, p);
                }
                if (block_ty && block_ty->is_variadic)
                    fprintf(f, ", ...");
            }
            fprintf(f, "))__cccc_blk->__invoke)(__cccc_blk");
            for (Node *arg = node->args; arg; arg = arg->next) {
                fprintf(f, ", ");
                //(b): same comma-in-arg-position hazard as ND_FUNCALL's
                // argument loop above.
                serialize_expr(f, vm, ctx, arg, 2);
            }
            fprintf(f, "); })");
            break;
        }

        case ND_MACRO_CALL:
        case ND_INIT_SPLICE:
            //c: both are comptime-internal and are consumed before this
            // function ever runs -- ND_MACRO_CALL is compiled away by
            // compile_all_macros/cc_eager_expand_macro_call during
            // cc_expand_macros (main.c), which always runs ahead of the
            // -m/a native build/--lowered serialization pass, and the one path
            // that could defer one into a global initializer
            // (has_pending_macro_init, parse.c) is resolved to concrete .data
            // bytes by cc_finalize_macro_gvar_inits, also inside
            // cc_expand_macros, before serialization starts. ND_INIT_SPLICE is
            // likewise expanded away by quote_substitute at comptime. Reaching
            // either case here means a macro/splice escaped expansion, which is
            // an internal invariant violation, not user-writable input -- fail
            // loudly and name the kind rather than emitting a silently-dropped
            // comment.
            serialize_fail(vm, node->tok, "internal error: %s reached the "
                           "serializer unexpanded (should have been resolved "
                           "during macro/comptime expansion)",
                           cc_node_kind_name(node->kind));
            break;

        default:
            //c: every reachable NodeKind is expected to have an explicit
            // case above (see native.md's "Serialized-output divergences"
            // section for the constructs that are intentionally dropped with a
            // diagnostic rather than serialized). This used to emit
            // "/* unsupported expr kind N */" and keep going -- in expression
            // position that fails the host build loudly, but in statement
            // position (serialize_stmt's own default: routes here and appends
            // ";") it produced a syntactically valid null statement: the
            // construct silently vanished and the native binary returned a
            // different answer than the VM (whole motivation). Fail
            // immediately and name the kind instead, so the next NodeKind added
            // without a case here is caught at implementation/test time rather
            // than silently miscompiling.
            if (node->tok)
                error_tok(vm, node->tok,
                          "internal error: no serializer case for %s (kind %d)",
                          cc_node_kind_name(node->kind), node->kind);
            else
                error(
                    "cccc: internal error: no serializer case for %s (kind %d)",
                    cc_node_kind_name(node->kind), node->kind);
            break;
    }

    if (need_parens)
        fprintf(f, ")");
}

// Kinds whose *result* can carry bits above the declared bit_width that the
// host container wouldn't otherwise truncate: arithmetic that can overflow
// the value's own N bits, a cast that (re)establishes the type, and the two
// unary ops that can set bits above N (~x always can; -x can too, e.g. the
// INT_MIN-style all-ones-into-sign-bit case). Deliberately excluded:
// comparisons/logical ops (int-valued, never produce a _BitInt result) and
// ND_MOD/ND_SHR/ND_BITAND/ND_BITOR/ND_BITXOR (structurally cannot widen an
// already-in-range operand's own value beyond N bits).
static bool bitint_op_needs_mask(NodeKind kind) {
    switch (kind) {
        case ND_ADD:
        case ND_SUB:
        case ND_MUL:
        case ND_DIV:
        case ND_SHL:
        case ND_NEG:
        case ND_BITNOT:
        case ND_CAST:
            return true;
        default:
            return false;
    }
}

// How a value-producing operation on `ty` is brought back to its width, as the
// VM's emit_bitint_trunc (src/core/codegen_emit.c) does. The host computes in
// the container serialize_type() picks from the size, or in int if that is
// narrower. More than 16 bytes never gets here.
typedef enum {
    BITINT_FITS,  // the container's own arithmetic wraps at the width
    BITINT_CAST,  // 8 or 16 bits: promoted to int, so convert back
    BITINT_SHIFT, // narrower than its container
} BitintMask;

static BitintMask bitint_mask(Type *ty, NodeKind kind) {
    if (!ty || ty->kind != TY_BITINT || ty->size > 16 ||
        !bitint_op_needs_mask(kind))
        return BITINT_FITS;
    if (ty->bit_width != ty->size * 8)
        return BITINT_SHIFT;
    return ty->size < 4 && kind != ND_CAST ? BITINT_CAST : BITINT_FITS;
}

// public serialize_expr entry point. Wraps serialize_expr_raw's own
// switch-on-node->kind body with a width mask when `node` is a _BitInt(N)
// result that needs one -- every recursive serialize_expr call inside the
// raw body (sub-expressions) re-enters here, so nested operands are masked
// at their own width independently.
//
// The shift-pair mirrors emit_bitint_trunc exactly, but must run in a fixed
// *computation* width (WT: `long`/`unsigned long`, 64 bits, or __int128 for
// a size==16 container) rather than the container type T itself -- casting
// straight to a narrow T (e.g. `signed char` for _BitInt(5)) and shifting
// there would be silently wrong, since C's integer promotions re-widen a
// char/short operand to `int` for the shift regardless of the preceding
// cast, making the shift amount (computed against T's own width) apply in
// the wrong width. Casting to WT first pins the shift's actual width; the
// outer "(T)" then narrows the already-correctly-truncated result back down
// to the container type, which is well-defined (two's-complement wrap on
// every host this project targets, same as any ordinary narrowing
// conversion).
//
// The left shift always runs on the *unsigned* wide type (UWT), even when
// `ty` is signed: `x << S` where x is a negative signed value is only
// well-defined starting C23 (two's-complement wraparound; UB before that),
// and clang warns on it (-Wshift-negative-value) regardless of the TU's own
// -std, since the generated file's #include chain can pull in headers
// parsed under a different effective mode. Shifting the unsigned bit
// pattern instead sidesteps the question entirely -- left shift of an
// unsigned type is always well-defined overflow-as-wraparound. The
// right shift then runs on the signed WT so it arithmetic-shifts (sign-
// extends) exactly like the VM's own SHR3, which is implementation-defined
// but universal on every real gcc/clang target.
static bool serialize_sequenced(FILE *f, VirtualMachine *vm,
                                SerializeContext *ctx, Node *node);

void serialize_expr(FILE *f, VirtualMachine *vm, SerializeContext *ctx,
                    Node *node, int parent_prec) {
    if (node)
        cc_stack_check(vm, node->tok);
    // No subtree of an effect-free one needs looking at again.
    bool pure = !ctx->seq_pure && node && !seq_has_effects(ctx, node);
    if (!ctx->seq_pure && !pure && serialize_sequenced(f, vm, ctx, node))
        return;
    ctx->seq_pure += pure;
    BitintMask mask = node ? bitint_mask(node->ty, node->kind) : BITINT_FITS;
    if (mask == BITINT_CAST) {
        fprintf(f, "((");
        serialize_type(f, ctx, node->ty);
        fprintf(f, ")(");
        serialize_expr_raw(f, vm, ctx, node, 0);
        fprintf(f, "))");
    } else if (mask == BITINT_SHIFT) {
        Type       *ty      = node->ty;
        bool        wide_wt = ty->size == 16;
        int         wt_bits = wide_wt ? 128 : 64;
        int         shift   = wt_bits - ty->bit_width;
        const char *wt =
            wide_wt ? (ty->is_unsigned ? "unsigned __int128" : "__int128")
                    : (ty->is_unsigned ? "unsigned long" : "long");
        const char *uwt = wide_wt ? "unsigned __int128" : "unsigned long";
        fprintf(f, "((");
        serialize_type(f, ctx, ty);
        fprintf(f, ")((%s)((%s)(", wt, uwt);
        serialize_expr_raw(f, vm, ctx, node, 0);
        fprintf(f, ") << %d) >> %d))", shift, shift);
    } else {
        serialize_expr_raw(f, vm, ctx, node, parent_prec);
    }
    ctx->seq_pure -= pure;
}

// ---- Evaluation order ----
//
// C leaves the order of a call's callee and arguments, a binary operator's
// operands and the two sides of `=` to the host compiler. Where it could be
// observed, they are held in temporaries in the VM's order: left to right, and
// for `=` the value before the target. Atomic builtins, block calls and an
// array of a returned struct are held the same way.

static bool seq_value_is_fixed(SerializeContext *ctx, Node *n);

// An lvalue whose location no other operand can move.
static bool seq_addr_is_fixed(SerializeContext *ctx, Node *n) {
    switch (n->kind) {
        case ND_VAR:
            return true;
        case ND_MEMBER:
            return seq_addr_is_fixed(ctx, n->lhs);
        case ND_DEREF:
            // The parser's own address temporary (`A op= B`, `A++`).
            if (n->lhs->kind == ND_VAR && n->lhs->var &&
                !strncmp(n->lhs->var->name, "__cccc_tmp", 10))
                return true;
            return seq_value_is_fixed(ctx, n->lhs);
        default:
            return false;
    }
}

// A value no other operand can change.
static bool seq_value_is_fixed(SerializeContext *ctx, Node *n) {
    if (seq_has_effects(ctx, n))
        return false;
    TypeKind k = n->ty ? n->ty->kind : TY_VOID;
    // An array stands for its address, a vector for its elements.
    bool array = k == TY_ARRAY && !n->ty->is_vector;
    switch (n->kind) {
        case ND_NUM:
            return true;
        case ND_VAR:
            // Includes the temporaries made here.
            return (n->var && (n->var->is_function ||
                               !strncmp(n->var->name, "__cccc_s", 8))) ||
                   k == TY_FUNC ||
                   array || k == TY_VLA ||
                   (n->ty && n->ty->is_const && !n->ty->is_volatile);
        case ND_MEMBER:
            return array && seq_addr_is_fixed(ctx, n->lhs);
        case ND_DEREF:
            return k == TY_FUNC && seq_value_is_fixed(ctx, n->lhs);
        case ND_ADDR:
            return seq_addr_is_fixed(ctx, n->lhs);
        case ND_CAST:
        case ND_NEG:
        case ND_NOT:
        case ND_BITNOT:
            return n->lhs && !node_misc(n)->va_form &&
                   seq_value_is_fixed(ctx, n->lhs);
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
            return seq_value_is_fixed(ctx, n->lhs) && seq_value_is_fixed(ctx, n->rhs);
        case ND_VECTOR_OP:
            return seq_value_is_fixed(ctx, n->lhs) &&
                   (!n->rhs || seq_value_is_fixed(ctx, n->rhs));
        default:
            return false;
    }
}

#define SEQ_MAX_CASTS 8

// An array inside a call's returned struct does not outlive the expression
// that reads it, so it cannot be held.
static bool seq_is_temporary_array(Node *n) {
    if (!n->ty || n->ty->kind != TY_ARRAY || n->ty->is_vector ||
        n->kind != ND_MEMBER)
        return false;
    while (n->kind == ND_MEMBER)
        n = n->lhs;
    return n->kind == ND_FUNCALL;
}

static Node *seq_strip_casts(Node *n) {
    for (int i = 0; i < SEQ_MAX_CASTS && n->kind == ND_CAST && n->lhs &&
                    !node_misc(n)->va_form;
         i++)
        n = n->lhs;
    return n;
}

// A returned struct's array is held by holding the whole struct, which lives
// as long as the statement expression; so only when the result carries no
// pointer into it.
static bool seq_can_hold_temp_array(Node *consumer, Node *n) {
    int depth = 0;
    for (; n->kind == ND_MEMBER; n = n->lhs)
        depth++;
    return depth <= SEQ_MAX_CASTS && consumer->ty && is_numeric(consumer->ty);
}

// A scalar local whose address is never taken: only an assignment to its name
// changes it.
static Obj *seq_stable_local(Node *n) {
    Obj *v = n->kind == ND_VAR ? n->var : NULL;
    if (!v || !v->is_local || v->is_static || v->is_function ||
        v->is_block_var || v->is_captured || v->addr_taken ||
        v->addr_escapes || !v->ty || v->ty->is_volatile || v->ty->is_atomic)
        return NULL;
    return v->ty->kind == TY_PTR || is_numeric(v->ty) ? v : NULL;
}

#define SEQ_WRITE_SCAN 256

// Whether evaluating `n` may assign `v`; a scan past the budget says yes.
static bool seq_may_write(Node *n, Obj *v, int *budget) {
    if (!n)
        return false;
    if (--*budget < 0)
        return true;
    switch (n->kind) {
        case ND_ASSIGN:
            if (n->lhs && n->lhs->kind == ND_VAR && n->lhs->var == v)
                return true;
            break;
        case ND_STMT_EXPR:
        case ND_ASM:
        case ND_MACRO_CALL:
            return true;
        default:
            break;
    }
    if (seq_may_write(n->lhs, v, budget) || seq_may_write(n->rhs, v, budget) ||
        seq_may_write(node_ctl(n)->cond, v, budget) ||
        seq_may_write(node_ctl(n)->then, v, budget) ||
        seq_may_write(node_ctl(n)->els, v, budget))
        return true;
    for (Node *a = n->args; a; a = a->next)
        if (seq_may_write(a, v, budget))
            return true;
    return false;
}

// `__auto_type` rejects a bit-field; a cast to its declared type gives a value.
static bool seq_is_bitfield(Node *n) {
    while (n->kind == ND_ASSIGN || n->kind == ND_COMMA)
        n = n->kind == ND_ASSIGN ? n->lhs : n->rhs;
    return n->kind == ND_MEMBER && n->member && n->member->is_bitfield &&
           n->ty && n->ty->size <= 16;
}

typedef struct {
    Node *node;
    bool  fixed; // stays where it is
    Node  var;
    Obj   obj;
    char  name[24];
    Node  casts[2 * SEQ_MAX_CASTS];
} SeqOperand;

// Print `node` with its operands sequenced; false if their order cannot matter.
static bool serialize_sequenced(FILE *f, VirtualMachine *vm,
                                SerializeContext *ctx, Node *node) {
    if (!node || !ctx->current_fn || node_misc(node)->va_form)
        return false;

    bool        is_call = node->kind == ND_FUNCALL ||
                          node->kind == ND_BLOCK_CALL;
    int         count = 2;
    const char *fetch = NULL;
    Node       *fobj = NULL, *fval = NULL;
    long long   fscale = 1;
    switch (node->kind) {
        case ND_FUNCALL:
        case ND_BLOCK_CALL:
            if (node->lhs->kind == ND_VAR && node->lhs->var &&
                (obj_is_reserved_builtin(node->lhs->var, "setjmp") ||
                 obj_is_reserved_builtin(node->lhs->var, "longjmp") ||
                 obj_is_reserved_builtin(node->lhs->var, "_setjmp") ||
                 obj_is_reserved_builtin(node->lhs->var, "_longjmp")))
                return false;
            count = 1;
            for (Node *a = node->args; a; a = a->next)
                count++;
            break;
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
        case ND_ASSIGN:
        case ND_EXCH:
            break;
        case ND_VECTOR_OP:
            if (!node->rhs)
                return false;
            break;
        case ND_CAS:
            count = 3;
            break;
        case ND_STMT_EXPR:
            fetch = atomic_fetch_builtin(vm, node, &fobj, &fval, &fscale);
            if (!fetch)
                return false;
            break;
        default:
            return false;
    }
    if (count < 2)
        return false;

    SeqOperand *ops = calloc(count, sizeof(*ops));
    if (is_call) {
        ops[0].node = node->lhs;
        int i       = 1;
        for (Node *a = node->args; a; a = a->next)
            ops[i++].node = a;
    } else if (node->kind == ND_ASSIGN) {
        ops[0].node = node->rhs;
        ops[1].node = node->lhs;
    } else if (node->kind == ND_CAS) {
        ops[0].node = node_atom(node)->cas_addr;
        ops[1].node = node_atom(node)->cas_old;
        ops[2].node = node_atom(node)->cas_new;
    } else if (fetch) {
        ops[0].node = fobj;
        ops[1].node = fval;
    } else {
        ops[0].node = node->lhs;
        ops[1].node = node->rhs;
    }

    int  moving = 0, last = -1;
    bool effects = false;
    for (int i = 0; i < count; i++) {
        Node *n     = ops[i].node;
        bool  fixed = is_noop_expr(n) || type_is_cccc_va_list(n->ty) ||
                     (seq_is_temporary_array(seq_strip_casts(n)) &&
                      !seq_can_hold_temp_array(node, seq_strip_casts(n))) ||
                     (node->kind == ND_ASSIGN && i == 1 ? seq_addr_is_fixed(ctx, n)
                                                        : seq_value_is_fixed(ctx, n));
        // A subscripted vector stands for its address too.
        if ((node->kind == ND_ADD || node->kind == ND_SUB) && n->ty &&
            n->ty->is_vector)
            fixed = seq_addr_is_fixed(ctx, n);
        ops[i].fixed = fixed;
    }
    // A local that nothing else can write stays where it is.
    for (int i = 0; i < count; i++) {
        Obj *v = ops[i].fixed || (node->kind == ND_ASSIGN && i == 1)
                     ? NULL
                     : seq_stable_local(seq_strip_casts(ops[i].node));
        int  budget = SEQ_WRITE_SCAN;
        for (int j = 0; v && j < count; j++)
            if (j != i && seq_may_write(ops[j].node, v, &budget))
                v = NULL;
        ops[i].fixed |= v != NULL;
    }
    for (int i = 0; i < count; i++) {
        if (ops[i].fixed)
            continue;
        moving++;
        last = i;
        effects |= seq_has_effects(ctx, ops[i].node);
    }
    if (moving < 2 || !effects) {
        free(ops);
        return false;
    }

    // The last operand stays inline: it already runs after the temporaries.
    fprintf(f, "__extension__ ({ ");
    for (int i = 0; i < last; i++) {
        SeqOperand *op = &ops[i];
        if (op->fixed)
            continue;
        Node *core  = op->node;
        int   depth = 0;
        while (core->kind == ND_CAST && core->lhs &&
               !node_misc(core)->va_form && depth < SEQ_MAX_CASTS) {
            core = core->lhs;
            depth++;
        }
        if (seq_is_temporary_array(core)) {
            while (core->kind == ND_MEMBER)
                core = core->lhs;
        }
        snprintf(op->name, sizeof op->name, "__cccc_s%d", ctx->seq_seq++);
        bool bitfield = seq_is_bitfield(core);
        fprintf(f, "__auto_type %s = ", op->name);
        if (bitfield) {
            fprintf(f, "(");
            serialize_type(f, ctx, unqualified(vm, core->ty));
            fprintf(f, ")");
        }
        serialize_value_expr(f, vm, ctx, core,
                             get_precedence(bitfield ? ND_CAST : ND_ASSIGN));
        fprintf(f, "; ");

        Type *ty = core->ty;
        if (ty && !ty->is_vector &&
            (ty->kind == TY_ARRAY || ty->kind == TY_VLA))
            ty = pointer_to(vm, ty->base);
        else if (ty && ty->kind == TY_FUNC)
            ty = pointer_to(vm, ty);
        op->obj.name = op->name;
        op->obj.ty   = ty;
        op->var = (Node){.kind = ND_VAR, .var = &op->obj, .ty = ty,
                         .tok = core->tok};
        int   used = 0;
        Node *top  = shell_reroot(op->node, core, &op->var, op->casts, &used);
        op->node   = top;
    }

    Node     copy = *node;
    Node    *args = NULL;
    NodeAtom cas;
    if (is_call) {
        args = calloc(count, sizeof(*args));
        copy.lhs = ops[0].node;
        for (int i = 1; i < count; i++) {
            args[i]      = *ops[i].node;
            args[i].next = i + 1 < count ? &args[i + 1] : NULL;
        }
        copy.args = count > 1 ? &args[1] : NULL;
    } else if (node->kind == ND_ASSIGN) {
        copy.rhs = ops[0].node;
    } else if (node->kind == ND_CAS) {
        cas      = *node_atom(node);
        copy.atom = &cas;
        cas.cas_addr = ops[0].node;
        cas.cas_old  = ops[1].node;
        cas.cas_new  = ops[2].node;
    } else if (!fetch) {
        copy.lhs = ops[0].node;
    }
    if (fetch)
        serialize_atomic_fetch(f, vm, ctx, node, fetch, ops[0].node,
                               ops[1].node, fscale);
    else
        serialize_expr(f, vm, ctx, &copy, 0);
    fprintf(f, "; })");
    for (int i = 0; i < count; i++) {
        seq_forget(ctx, &ops[i].var);
        for (int k = 0; k < 2 * SEQ_MAX_CASTS; k++)
            seq_forget(ctx, &ops[i].casts[k]);
        if (args)
            seq_forget(ctx, &args[i]);
    }
    seq_forget(ctx, &copy);
    free(args);
    free(ops);
    return true;
}

// True when printing `a` then `b` in one call could be observed in the host's
// order.
bool seq_pair_needs_order(SerializeContext *ctx, Node *a, Node *b) {
    return !seq_value_is_fixed(ctx, a) && !seq_value_is_fixed(ctx, b) &&
           (seq_has_effects(ctx, a) || seq_has_effects(ctx, b));
}

// new_inc_dec lowers a postfix `A++` to
// `(typeof A)((A += 1) + -1)`, and to_assign() further lowers the `+= 1`
// into `(tmp = &A, *tmp = *tmp + 1)`. The trailing `+ -1` reconstructs the
// pre-increment value `A++` must yield -- dead in any value-discarding
// position, and its own `-Wunused-value` trigger. In such a position the
// caller routes the node here instead of serialize_expr(): peel the
// is_inc_dec_result cast and the compensating ND_ADD and emit only the
// store. Structural, so `A--` (compensating term `+ 1`), a pointer operand
// (term scaled by the element size) and a floating operand (`+ -1.0`) are
// all handled without a per-case check. Anything else is forwarded intact.
void serialize_discard_expr(FILE *f, VirtualMachine *vm, SerializeContext *ctx,
                            Node *node, int parent_prec) {
    if (node && node->kind == ND_CAST && node->is_inc_dec_result) {
        // Shape: ND_CAST(is_inc_dec_result) -> ND_ADD(<rmw>, <compensating>),
        // where <rmw> is to_assign()'s `(tmp = &A, *tmp = *tmp + n)` comma,
        // usually wrapped in a promotion ND_CAST that usual_arith_conv()
        // inserted (a no-op int->int for a plain int operand, a real
        // (double)/(T *) for a float/pointer operand). Descend to the comma
        // and emit only that -- the surrounding cast and the compensating
        // term both exist solely to reconstruct `A++`'s value, dead here.
        Node *rmw = node->lhs;
        if (rmw && rmw->kind == ND_COMMA) { // a bit-field: drop the old value
            serialize_discard_expr(f, vm, ctx, rmw->lhs, parent_prec);
            return;
        }
        if (rmw && rmw->kind == ND_ADD && rmw->lhs) {
            rmw = rmw->lhs;
            while (rmw && rmw->kind == ND_CAST && rmw->lhs)
                rmw = rmw->lhs;
            serialize_discard_expr(f, vm, ctx, rmw, parent_prec);
            return;
        }
    }
    Node     *fetch_obj, *fetch_val;
    long long fetch_scale;
    if (node && node->kind == ND_STMT_EXPR && node->is_atomic_rmw &&
        !atomic_fetch_builtin(vm, node, &fetch_obj, &fetch_val, &fetch_scale)) {
        // The last two statements only copy out and read back the result.
        fprintf(f, "({\n");
        for (Node *s = node->body; s && s->next && s->next->next; s = s->next)
            serialize_stmt(f, vm, ctx, s, 1);
        fprintf(f, "})");
        return;
    }
    if (opaque_bitfield_assign(node)) {
        serialize_opaque_bitfield_write(f, vm, ctx, node, true);
        return;
    }
    // Both operands of a source-level `a, b` are discarded here.
    if (node && node->kind == ND_COMMA && node->is_user_comma &&
        !is_noop_expr(node->lhs) && !is_noop_expr(node->rhs)) {
        bool parens = parent_prec > get_precedence(ND_COMMA);
        if (parens)
            fprintf(f, "(");
        serialize_discard_expr(f, vm, ctx, node->lhs, get_precedence(ND_COMMA));
        fprintf(f, " , ");
        serialize_discard_expr(f, vm, ctx, node->rhs,
                               get_precedence(ND_COMMA) + 1);
        if (parens)
            fprintf(f, ")");
        return;
    }
    // `s.f += 1` lowers to (tmp = &s, s.f = ...): the chain's value is
    // dropped too, so its trailing bit-field store skips the re-extract.
    if (node && node->kind == ND_COMMA && !is_noop_expr(node->lhs) &&
        !is_noop_expr(node->rhs)) {
        Node *tail = node->rhs;
        while (tail->kind == ND_COMMA && !is_noop_expr(tail->rhs))
            tail = tail->rhs;
        if (opaque_bitfield_assign(tail)) {
            bool parens = parent_prec > get_precedence(ND_COMMA);
            if (parens)
                fprintf(f, "(");
            serialize_expr(f, vm, ctx, node->lhs, get_precedence(ND_COMMA));
            fprintf(f, " , ");
            serialize_discard_expr(f, vm, ctx, node->rhs,
                                   get_precedence(ND_COMMA) + 1);
            if (parens)
                fprintf(f, ")");
            return;
        }
    }
    serialize_expr(f, vm, ctx, node, parent_prec);
}
