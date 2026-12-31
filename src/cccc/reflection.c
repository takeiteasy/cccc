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

// Reflection API for pragma macros
// Provides type introspection and AST construction functions

#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"
#include "host.h"
#include "tooling.h"
#include "tooling.h"
#include "ast_walk.h"
#include "comptime_policy.h"
#include "parse_internal.h"
#include "serialize_internal.h"
#include "driver.h"

// reflection.h's prototypes make any drift from a definition below a compile
// error (conflicting declaration).
#define CCCC_REFLECTION_PROTOTYPES_ONLY
#define __CCCC_TAG(n) n
#include "../../include/cccc/reflection.h"

// Aliases so the public API types match reflection.h
typedef Type         Type;
typedef Node         Node;
typedef Obj          Obj;
typedef Member       Member;
typedef EnumConstant EnumConstant;
typedef Token        Token;
typedef TypeKind     TypeKind;
typedef NodeKind     NodeKind;
typedef AttrTarget   AttrTarget;

// Compiler-internal global tracking the VM live for the current compile.
// Seeded once by the VM hook registry_init and save/restored around macro
// execution windows (see src/cccc/macros.c) -- no builtin exposes it directly
// any more; every
// __builtin_* below reads it internally instead of taking a VirtualMachine*
// parameter.
VirtualMachine *__builtin_current_vm = NULL;

// ============================================================================
// Internal Helpers (replicate static functions from parse.c)
// ============================================================================

// A builtin reports against the call that is running it: unlike error(), which
// exits, that unwinds to a reload or the REPL.
static noreturn void builtin_error(VirtualMachine *vm, const char *fmt, ...) {
    char    buf[4096];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (vm && vm->compiler.comptime.macro_call_tok)
        error_tok(vm, cc_comptime_site_tok(vm), "%s", buf);
    error("%s", buf);
}

// Linking builtins reject a node that would contain itself or repeat in a
// list; later compiler walks loop or recurse forever on such a cycle.
static noreturn void reflect_link_error_at(VirtualMachine *vm, Token *fallback,
                                           const char *msg) {
    Token *tok = vm->compiler.comptime.macro_call_tok ? cc_comptime_site_tok(vm)
                                             : fallback;
    if (tok)
        error_tok(vm, tok, "%s", msg);
    error("%s", msg);
}

static noreturn void reflect_link_error(VirtualMachine *vm, const char *msg) {
    reflect_link_error_at(vm, NULL, msg);
}

// A builder handed a NULL entry (usually a lookup that missed) fails at the
// call instead of building a shorter list.
static void reflect_null_entry_error(VirtualMachine *vm, const char *what,
                                     int index) {
    char msg[128];
    snprintf(msg, sizeof msg, "%s %d is NULL", what, index + 1);
    reflect_link_error(vm, msg);
}

static void reflect_require(VirtualMachine *vm, const void *arg,
                            const char *what) {
    if (arg)
        return;
    char msg[128];
    snprintf(msg, sizeof msg, "%s is NULL", what);
    reflect_link_error(vm, msg);
}

static void reflect_check_no_null(VirtualMachine *vm, Node **nodes, int count,
                                  const char *what) {
    if (count > 0 && !nodes)
        reflect_null_entry_error(vm, what, 0);
    for (int i = 0; i < count; i++)
        if (!nodes[i])
            reflect_null_entry_error(vm, what, i);
}

typedef struct {
    const Node *target;
    bool        hit;
} ReachCtx;

static void reach_visit(Node *n, void *user) {
    ReachCtx *r = user;
    if (n == r->target)
        r->hit = true;
}

// True when `target` is `from` or reachable from it through any child field.
static bool node_reaches(Node *from, const Node *target) {
    ReachCtx r = {target, false};
    serialize_ast_walk(from, reach_visit, &r);
    return r.hit;
}

static bool node_in_chain(const Node *head, const Node *n) {
    for (; head; head = head->next)
        if (head == n)
            return true;
    return false;
}

static int node_ptr_cmp(const void *a, const void *b) {
    uintptr_t x = (uintptr_t)*(Node *const *)a, y = (uintptr_t)*(Node *const *)b;
    return x < y ? -1 : x > y;
}

// Rejects a list that names one node twice; chaining it through `next` would
// close a loop. A NULL entry is skipped.
static void reflect_check_unique(VirtualMachine *vm, Node **nodes, int count) {
    if (!nodes || count < 2)
        return;
    Node **copy = malloc((size_t)count * sizeof *copy);
    if (!copy)
        return;
    int n = 0;
    for (int i = 0; i < count; i++) {
        if (nodes[i])
            copy[n++] = nodes[i];
    }
    qsort(copy, (size_t)n, sizeof *copy, node_ptr_cmp);
    bool dup = false;
    for (int i = 1; i < n && !dup; i++)
        dup = copy[i] == copy[i - 1];
    free(copy);
    if (dup)
        reflect_link_error(vm, "node appears twice in one list; build a "
                               "separate node for each entry");
}

// Node.list_link. A builtin that writes a caller's ->next claims the node;
// claiming one a builtin already linked would rewrite the earlier list.
enum { LINK_FREE = 0, LINK_PENDING = 1, LINK_LINKED = 2 };

static void reflect_claim(VirtualMachine *vm, Node *n, uint8_t state,
                          bool allow_pending) {
    if (n->list_link == LINK_LINKED ||
        (n->list_link == LINK_PENDING && !allow_pending))
        reflect_link_error_at(vm, n->tok,
                              "node is already in another list; use CopyNode "
                              "to build a separate node for each use");
    n->list_link = state;
}

// A list builtin takes `n` into its list.
static void reflect_link(VirtualMachine *vm, Node *n) {
    reflect_claim(vm, n, LINK_LINKED, false);
}

// A quote splice or a lifted macro result takes a NodeList chain (pending) or
// a free node.
void cc_claim_spliced_chain(VirtualMachine *vm, Node *head) {
    for (Node *n = head; n; n = n->next)
        reflect_claim(vm, n, LINK_LINKED, true);
}

static bool type_holds_by_value(const Type *ty, const Type *target) {
    if (!ty)
        return false;
    if (ty == target || (type_agg(ty)->members &&
                         type_agg(ty)->members == type_agg(target)->members))
        return true;
    if (ty->kind == TY_ARRAY || ty->kind == TY_VLA)
        return type_holds_by_value(ty->base, target);
    if (ty->kind == TY_STRUCT || ty->kind == TY_UNION)
        for (const Member *m = type_agg(ty)->members; m; m = m->next)
            if (type_holds_by_value(m->ty, target))
                return true;
    return false;
}

static Obj *reflect_new_var(VirtualMachine *vm, char *name, int name_len,
                            Type *ty) {
    Obj *var = arena_alloc(&vm->compiler.parser_arena, sizeof(Obj));
    memset(var, 0, sizeof(Obj));
    var->name  = name;
    var->ty    = ty;
    var->align = ty->align;
    return var;
}

static char *reflect_unique_name(VirtualMachine *vm) {
    return arena_format(vm, ".L..%d", vm->compiler.unique_name_counter++);
}

CC_BUILTIN_CSTR(__builtin_gensym, 1);
const char *__builtin_gensym(const char *prefix) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !prefix)
        return NULL;
    return arena_format(vm, "%s__%d", prefix,
                        cc_tooling(vm)->macro_gensym_counter++);
}

CC_BUILTIN_CSTR(__builtin_plugin_option, 1);
const char *__builtin_plugin_option(const char *key) {
    return cccc_comptime_tool.plugin_option
               ? cccc_comptime_tool.plugin_option(key)
               : NULL;
}

CC_BUILTIN(__builtin_ast_current_token, 0);
Token *__builtin_ast_current_token(void) {
    VirtualMachine *vm = __builtin_current_vm;
    return vm ? cc_one_token_list(vm, vm->compiler.comptime.macro_call_tok) : NULL;
}

CC_BUILTIN(__builtin_ast_synthetic_token, 1);
Token *__builtin_ast_synthetic_token(const char *label) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;

    if (!label || !label[0])
        label = "generated";

    char  *display_name = arena_format(vm, "<cccc macro: %s>", label);
    char  *contents     = arena_format(vm, "%s\n", label);
    File  *file         = new_file(vm, display_name, 0, contents);

    Token *tok = arena_alloc(&vm->compiler.parser_arena, sizeof(Token));
    memset(tok, 0, sizeof(Token));
    tok->kind     = TK_IDENT;
    tok->loc      = contents;
    tok->len      = (int)strlen(label);
    tok->file     = file;
    tok->filename = file->display_name;
    tok->line_no  = 1;
    tok->col_no   = 1;
    // stamp the live expansion chain so a diagnostic against this
    // synthetic token (which otherwise carries no source position at all)
    // still gets an "in expansion of ..." backtrace.
    tok_rare_mut(vm, tok)->expansion = vm->compiler.comptime.expansion_stack;
    return cc_one_token_list(vm, tok);
}

CC_BUILTIN(__builtin_ast_token_from_node, 1);
Token *__builtin_ast_token_from_node(Node *node) {
    VirtualMachine *vm = __builtin_current_vm;
    return vm && node ? cc_one_token_list(vm, node->tok) : NULL;
}

CC_BUILTIN(__builtin_ast_set_token, 2);
Node *__builtin_ast_set_token(Node *node, Token *tok) {
    if (node)
        node->tok = tok;
    return node;
}

CC_BUILTIN(__builtin_ast_copy_location, 2);
Node *__builtin_ast_copy_location(Node *dst, Node *src) {
    if (dst)
        dst->tok = src ? src->tok : NULL;
    return dst;
}

static Obj *reflect_new_gvar(VirtualMachine *vm, char *name, int name_len,
                             Type *ty) {
    Obj *var             = reflect_new_var(vm, name, name_len, ty);
    var->next            = vm->compiler.globals;
    var->is_static       = true;
    var->is_definition   = true;
    vm->compiler.globals = var;
    return var;
}

static Obj *reflect_new_anon_gvar(VirtualMachine *vm, Type *ty) {
    char *name = reflect_unique_name(vm);
    return reflect_new_gvar(vm, name, strlen(name), ty);
}

// ============================================================================
// Type Lookup and Introspection
// ============================================================================

// Walk the current scope chain for a struct/union/enum tag OR typedef
// registered under `name`. Factored out of __builtin_ast_find_type so it
// can be retried once after a demand-driven splice attempt.
static Type *find_type_in_scope(VirtualMachine *vm, const char *name,
                                size_t name_len) {
    for (Scope *sc = vm->compiler.scope; sc; sc = sc->next) {
        // First search struct/union/enum tags
        for (TagScopeNode *node = sc->tags; node; node = node->next) {
            if (node->name_len == (int)name_len &&
                strncmp(node->name, name, name_len) == 0) {
                return node->ty;
            }
        }
        // Also search typedefs (stored in vars with type_def set)
        for (VarScopeNode *node = sc->vars; node; node = node->next) {
            if (node->type_def && node->name_len == (int)name_len &&
                strncmp(node->name, name, name_len) == 0) {
                return node->type_def;
            }
        }
    }
    return NULL;
}

// The name in "struct X", "union X" or "enum X", with the kind it asks for.
static const char *tag_spelling(const char *name, TypeKind *kind) {
    static const struct {
        const char *word;
        TypeKind    kind;
    } words[] = {{"struct", TY_STRUCT}, {"union", TY_UNION}, {"enum", TY_ENUM}};
    name += strspn(name, " \t");
    for (int i = 0; i < 3; i++) {
        size_t len = strlen(words[i].word);
        size_t gap = strncmp(name, words[i].word, len)
                         ? 0
                         : strspn(name + len, " \t");
        if (gap) {
            *kind = words[i].kind;
            return name + len + gap;
        }
    }
    return NULL;
}

static Type *find_tag_in_scope(VirtualMachine *vm, const char *name,
                               TypeKind kind) {
    int len = (int)strlen(name);
    for (Scope *sc = vm->compiler.scope; sc; sc = sc->next)
        for (TagScopeNode *node = sc->tags; node; node = node->next)
            if (node->name_len == len && !strncmp(node->name, name, len))
                return node->ty->kind == kind ? node->ty : NULL;
    return NULL;
}

CC_BUILTIN(__builtin_ast_find_type, 1);
Type *__builtin_ast_find_type(const char *name) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !name)
        return NULL;

    TypeKind    kind;
    const char *tag = tag_spelling(name, &kind);
    if (tag) {
        Type *ty = find_tag_in_scope(vm, tag, kind);
        if (ty ||
            !cc_comptime_resolve_type_name(vm, tag, (int)strlen(tag)))
            return ty;
        return find_tag_in_scope(vm, tag, kind);
    }

    size_t name_len = strlen(name);

    Type  *ty       = find_type_in_scope(vm, name, name_len);
    if (ty)
        return ty;

    // GetType("Name") (and FindType et al) run at comptime *execution*
    // time -- there is no identifier token to intercept on a miss the way
    // is_typename()/find_tag() do during the comptime *parse*, so retry
    // once here by plain name against the same demand-driven declaration
    // index instead. Not gated on in_macro_mode: this runs after
    // compile_macro_program has already reset it to false (see
    // comptime_index_splice's comment, src/cccc/macros.c).
    if (cc_comptime_resolve_type_name(vm, name, (int)name_len))
        return find_type_in_scope(vm, name, name_len);

    return NULL;
}

CC_BUILTIN(__builtin_ast_type_exists, 1);
bool __builtin_ast_type_exists(const char *name) {
    return __builtin_ast_find_type(name) != NULL;
}

// Resolve a standard base-type *spelling* -- including multi-word forms
// ("unsigned char", "long long", "signed int", "long double _Complex") --
// to its canonical Type*. This mirrors the counter->Type switch in
// declspec() (src/core/parse_types.c) and must stay in sync with it. Word
// order is irrelevant, matching C23 6.7.2p2. Returns NULL for anything that is not a
// recognised base-type spelling; the caller then falls back to a typedef/
// tag lookup. declspec() itself is not reused: it is a parser entry point
// that error_tok()s on invalid combinations, warns on the empty spelling,
// and can *define* struct/enum tags as a side effect.
static Type *base_type_from_spelling(const char *name) {
    if (strcmp(name, "_Float16") == 0)
        return ty_float16;
    if (strcmp(name, "_Decimal32") == 0)
        return ty_decimal32;
    if (strcmp(name, "_Decimal64") == 0)
        return ty_decimal64;
    if (strcmp(name, "_Decimal128") == 0)
        return ty_decimal128;

    enum {
        VOID      = 1 << 0,
        BOOL      = 1 << 2,
        CHAR      = 1 << 4,
        SHORT     = 1 << 6,
        INT       = 1 << 8,
        LONG      = 1 << 10,
        FLOAT     = 1 << 12,
        DOUBLE    = 1 << 14,
        SIGNED    = 1 << 17,
        UNSIGNED  = 1 << 18,
        COMPLEX   = 1 << 19,
        IMAGINARY = 1 << 20,
    };

    int         counter = 0;
    const char *p       = name;
    while (*p) {
        while (*p == ' ' || *p == '\t')
            p++;
        if (!*p)
            break;
        const char *start = p;
        while (*p && *p != ' ' && *p != '\t')
            p++;
        size_t n = (size_t)(p - start);
#define WORD(s) (n == sizeof(s) - 1 && memcmp(start, s, n) == 0)
        if (WORD("void"))
            counter += VOID;
        else if (WORD("_Bool") || WORD("bool"))
            counter += BOOL;
        else if (WORD("char"))
            counter += CHAR;
        else if (WORD("short"))
            counter += SHORT;
        else if (WORD("int"))
            counter += INT;
        else if (WORD("long"))
            counter += LONG;
        else if (WORD("float"))
            counter += FLOAT;
        else if (WORD("double"))
            counter += DOUBLE;
        else if (WORD("signed"))
            counter |= SIGNED;
        else if (WORD("unsigned"))
            counter |= UNSIGNED;
        else if (WORD("_Complex"))
            counter += COMPLEX;
        else if (WORD("_Imaginary"))
            counter += IMAGINARY;
        else
            return NULL;
#undef WORD
    }
    if (counter == 0)
        return NULL;

    switch (counter) {
        case VOID:
            return ty_void;
        case BOOL:
            return ty_bool;
        case CHAR:
            return ty_char;
        case SIGNED + CHAR:
            return ty_schar;
        case UNSIGNED + CHAR:
            return ty_uchar;
        case SHORT:
        case SHORT + INT:
        case SIGNED + SHORT:
        case SIGNED + SHORT + INT:
            return ty_short;
        case UNSIGNED + SHORT:
        case UNSIGNED + SHORT + INT:
            return ty_ushort;
        case INT:
        case SIGNED:
        case SIGNED + INT:
            return ty_int;
        case UNSIGNED:
        case UNSIGNED + INT:
            return ty_uint;
        case LONG:
        case LONG + INT:
        case SIGNED + LONG:
        case SIGNED + LONG + INT:
            return ty_long;
        case LONG + LONG:
        case LONG + LONG + INT:
        case SIGNED + LONG + LONG:
        case SIGNED + LONG + LONG + INT:
            return ty_llong;
        case UNSIGNED + LONG:
        case UNSIGNED + LONG + INT:
            return ty_ulong;
        case UNSIGNED + LONG + LONG:
        case UNSIGNED + LONG + LONG + INT:
            return ty_ullong;
        case FLOAT:
            return ty_float;
        case FLOAT + COMPLEX:
        case FLOAT + IMAGINARY:
            return ty_fcomplex;
        case DOUBLE:
            return ty_double;
        case DOUBLE + COMPLEX:
        case DOUBLE + IMAGINARY:
        case COMPLEX:
        case IMAGINARY:
            return ty_dcomplex;
        case LONG + DOUBLE:
            return ty_ldouble;
        case LONG + DOUBLE + COMPLEX:
        case LONG + DOUBLE + IMAGINARY:
            return ty_ldcomplex;
        default:
            return NULL;
    }
}

CC_BUILTIN(__builtin_ast_get_type, 1);
Type *__builtin_ast_get_type(const char *name) {
    if (!name)
        return NULL;

    Type *ty = base_type_from_spelling(name);
    if (ty)
        return ty;

    ty = __builtin_ast_find_type(name);
    if (ty)
        return ty;

    // an unresolved name used to return NULL, which then flowed
    // silently through MakeConst/MakeArray/GlobalVar (each just returns
    // NULL on a NULL input) into malformed emitted C with no diagnostic.
    // GetType()'s contract is "give me the type" -- fail loudly here.
    // FindType(name)/TypeExists(name) remain the probing entry points that
    // return NULL/false on a miss (they share this same lookup path).
    VirtualMachine *vm = __builtin_current_vm;
    builtin_error(vm,
                  "GetType: unknown type name '%s'; use FindType(name) or "
                  "TypeExists(name) to probe for an optional type",
                  name);
}

CC_BUILTIN(__builtin_ast_type_kind, 1);
TypeKind __builtin_ast_type_kind(Type *ty) {
    return ty ? ty->kind : TY_VOID;
}

CC_BUILTIN(__builtin_ast_type_size, 1);
int __builtin_ast_type_size(Type *ty) {
    return ty ? ty->size : 0;
}

CC_BUILTIN(__builtin_ast_type_align, 1);
int __builtin_ast_type_align(Type *ty) {
    return ty ? ty->align : 0;
}

CC_BUILTIN(__builtin_ast_type_is_unsigned, 1);
bool __builtin_ast_type_is_unsigned(Type *ty) {
    return ty ? ty->is_unsigned : false;
}

CC_BUILTIN(__builtin_ast_type_is_const, 1);
bool __builtin_ast_type_is_const(Type *ty) {
    return ty ? ty->is_const : false;
}

CC_BUILTIN(__builtin_ast_type_is_volatile, 1);
bool __builtin_ast_type_is_volatile(Type *ty) {
    return ty ? ty->is_volatile : false;
}

CC_BUILTIN(__builtin_ast_type_is_atomic, 1);
bool __builtin_ast_type_is_atomic(Type *ty) {
    return ty ? ty->is_atomic : false;
}

CC_BUILTIN(__builtin_ast_type_is_vector, 1);
bool __builtin_ast_type_is_vector(Type *ty) {
    return ty ? ty->is_vector : false;
}

CC_BUILTIN(__builtin_ast_type_bit_width, 1);
int __builtin_ast_type_bit_width(Type *ty) {
    if (!ty || !is_integer(ty))
        return 0;
    return ty->kind == TY_BITINT ? ty->bit_width : ty->size * 8;
}

CC_BUILTIN(__builtin_ast_type_unqualified, 1);
Type *__builtin_ast_type_unqualified(Type *ty) {
    VirtualMachine *vm = __builtin_current_vm;
    return vm ? unqualified(vm, ty) : NULL;
}

CC_BUILTIN(__builtin_ast_type_same, 2);
bool __builtin_ast_type_same(Type *a, Type *b) {
    VirtualMachine *vm = __builtin_current_vm;
    return vm && a && b && is_compatible(unqualified(vm, a), unqualified(vm, b));
}

CC_BUILTIN(__builtin_ast_type_base, 1);
Type *__builtin_ast_type_base(Type *ty) {
    if (!ty)
        return NULL;
    if (ty->kind != TY_PTR && ty->kind != TY_ARRAY && ty->kind != TY_VLA &&
        ty->kind != TY_COMPLEX)
        return NULL;
    return ty->base;
}

CC_BUILTIN(__builtin_ast_type_array_len, 1);
int __builtin_ast_type_array_len(Type *ty) {
    if (!ty || ty->kind != TY_ARRAY)
        return -1;
    return ty->array_len;
}

CC_BUILTIN(__builtin_ast_type_vla_len, 1);
Node *__builtin_ast_type_vla_len(Type *ty) {
    return ty && ty->kind == TY_VLA ? type_arr(ty)->vla_len : NULL;
}

static bool type_is_callable(const Type *ty) {
    return ty && (ty->kind == TY_FUNC || ty->kind == TY_BLOCK);
}

CC_BUILTIN(__builtin_ast_type_return_type, 1);
Type *__builtin_ast_type_return_type(Type *ty) {
    if (!type_is_callable(ty))
        return NULL;
    return ty->return_ty;
}

CC_BUILTIN(__builtin_ast_type_param_count, 1);
int __builtin_ast_type_param_count(Type *ty) {
    if (!type_is_callable(ty))
        return -1;

    int count = 0;
    for (Type *p = ty->params; p; p = p->next)
        count++;
    return count;
}

CC_BUILTIN(__builtin_ast_type_param_at, 2);
Type *__builtin_ast_type_param_at(Type *ty, int index) {
    if (!type_is_callable(ty) || index < 0)
        return NULL;

    Type *p = ty->params;
    for (int i = 0; i < index && p; i++)
        p = p->next;
    return p;
}

CC_BUILTIN(__builtin_ast_type_is_variadic, 1);
bool __builtin_ast_type_is_variadic(Type *ty) {
    if (!type_is_callable(ty))
        return false;
    return ty->is_variadic;
}

// A declarator overwrites ->name on the shared Type it declares (a variable or
// parameter name, even on the singleton `int`), so the name comes from the tag
// or typedef tokens kept in TypeAgg instead. An untagged aggregate or alias
// copy finds its typedef through ->origin.
static Token *type_name_token(Type *ty) {
    if (!ty)
        return NULL;
    if ((ty->kind == TY_STRUCT || ty->kind == TY_UNION) &&
        type_agg(ty)->struct_tag)
        return type_agg(ty)->struct_tag;
    if (ty->kind == TY_ENUM && type_agg(ty)->enum_tag)
        return type_agg(ty)->enum_tag;
    for (Type *t = ty; t; t = t->origin)
        if (type_agg(t)->typedef_name)
            return type_agg(t)->typedef_name;
    return NULL;
}

// Spelling of an unaliased builtin scalar, NULL for any other type.
static const char *builtin_type_spelling(VirtualMachine *vm, Type *ty) {
    bool u = ty->is_unsigned;
    switch (ty->kind) {
        case TY_VOID:
            return "void";
        case TY_BOOL:
            return vm->compiler.c_std >= CCCC_STD_C23 ? "bool" : "_Bool";
        case TY_CHAR:
            return u ? "unsigned char" : ty->is_signed_char ? "signed char" : "char";
        case TY_SHORT:
            return u ? "unsigned short" : "short";
        case TY_INT:
            return u ? "unsigned int" : "int";
        case TY_LONG:
            if (ty->is_long_long)
                return u ? "unsigned long long" : "long long";
            return u ? "unsigned long" : "long";
        case TY_FLOAT:
            return "float";
        case TY_DOUBLE:
            return "double";
        case TY_LDOUBLE:
            return "long double";
        case TY_FLOAT16:
            return "_Float16";
        case TY_DECIMAL32:
            return "_Decimal32";
        case TY_DECIMAL64:
            return "_Decimal64";
        case TY_DECIMAL128:
            return "_Decimal128";
        default:
            return NULL;
    }
}

CC_BUILTIN_CSTR(__builtin_ast_type_name, 1);
const char *__builtin_ast_type_name(Type *ty) {
    VirtualMachine *vm   = __builtin_current_vm;
    Token          *name = type_name_token(ty);
    if (!name) {
        const char *spelling = ty && vm ? builtin_type_spelling(vm, ty) : NULL;
        return spelling ? arena_strdup(vm, spelling) : NULL;
    }

    // Extract string from token into an arena-allocated buffer -- a shared
    // static buffer would alias across calls (e.g. for callers building a
    // name array across multiple types).
    int   len    = name->len;
    char *buffer = arena_alloc(&vm->compiler.parser_arena, len + 1);
    memcpy(buffer, name->loc, len);
    buffer[len] = '\0';
    return buffer;
}

// __builtin_ast_type_c_name: returns a valid C identifier fragment for a type,
// suitable for naming generated functions like sum_<T>/map_<T>.
// For builtin scalar types, we always use the kind-based name (e.g. "int",
// "ulong"), so a typedef alias (e.g. `typedef int wchar_t`) never produces a
// misleading name like `sum_wchar_t` for `int`.
// For non-scalar named types (structs, enums, user typedefs) the tag or
// typedef name is used.
CC_BUILTIN_CSTR(__builtin_ast_type_c_name, 1);
const char *__builtin_ast_type_c_name(Type *ty) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !ty)
        return NULL;

    const char *base = NULL;
    switch (ty->kind) {
        case TY_BOOL:
            base = "bool";
            break;
        case TY_CHAR:
            base = ty->is_unsigned ? "uchar" : ty->is_signed_char ? "schar" : "char";
            break;
        case TY_SHORT:
            base = ty->is_unsigned ? "ushort" : "short";
            break;
        case TY_INT:
            base = ty->is_unsigned ? "uint" : "int";
            break;
        case TY_LONG:
            base = ty->is_unsigned ? "ulong" : "long";
            break;
        case TY_FLOAT:
            base = "float";
            break;
        case TY_DOUBLE:
            base = "double";
            break;
        case TY_LDOUBLE:
            base = "ldouble";
            break;
        case TY_FLOAT16:
            base = "_Float16";
            break;
        case TY_DECIMAL32:
            base = "_Decimal32";
            break;
        case TY_DECIMAL64:
            base = "_Decimal64";
            break;
        case TY_DECIMAL128:
            base = "_Decimal128";
            break;
        default:
            break;
    }
    if (base)
        return arena_strdup(vm, base);

    if (type_name_token(ty))
        return __builtin_ast_type_name(ty);

    return NULL;
}

CC_BUILTIN(__builtin_ast_make_pointer, 1);
Type *__builtin_ast_make_pointer(Type *base) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, base, "MakePointer: base type");
    return pointer_to(vm, base);
}

static Type *built_array(VirtualMachine *vm, const char *builder, Type *base,
                         int len) {
    const char *problem = cc_element_type_error(base);
    if (!problem && base->size > 0 && len > INT_MAX / base->size)
        problem = "array is larger than 2 GiB";
    if (problem) {
        char msg[128];
        snprintf(msg, sizeof msg, "%s: %s", builder, problem);
        reflect_link_error(vm, msg);
    }
    return array_of(vm, base, len);
}

CC_BUILTIN(__builtin_ast_make_array, 2);
Type *__builtin_ast_make_array(Type *base, int len) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, base, "MakeArray: element type");
    if (len < 0)
        reflect_link_error(vm, "MakeArray: length is negative");
    return built_array(vm, "MakeArray", base, len);
}

// ============================================================================
// Enum Reflection
// ============================================================================

CC_BUILTIN(__builtin_ast_enum_count, 1);
int __builtin_ast_enum_count(Type *enum_type) {
    VirtualMachine *vm = __builtin_current_vm;
    (void)vm; // Unused but kept for API consistency
    if (!enum_type || enum_type->kind != TY_ENUM)
        return -1;

    int count = 0;
    for (EnumConstant *ec = type_agg(enum_type)->enum_constants; ec;
         ec               = ec->next)
        count++;
    return count;
}

CC_BUILTIN(__builtin_ast_enum_at, 2);
EnumConstant *__builtin_ast_enum_at(Type *enum_type, int index) {
    VirtualMachine *vm = __builtin_current_vm;
    (void)vm;
    if (!enum_type || enum_type->kind != TY_ENUM || index < 0)
        return NULL;

    EnumConstant *ec = type_agg(enum_type)->enum_constants;
    for (int i = 0; i < index && ec; i++)
        ec = ec->next;
    return ec;
}

CC_BUILTIN(__builtin_ast_enum_find, 2);
EnumConstant *__builtin_ast_enum_find(Type *enum_type, const char *name) {
    VirtualMachine *vm = __builtin_current_vm;
    (void)vm;
    if (!enum_type || enum_type->kind != TY_ENUM || !name)
        return NULL;

    for (EnumConstant *ec = type_agg(enum_type)->enum_constants; ec;
         ec               = ec->next)
        if (strlen(ec->name) == strlen(name) &&
            strncmp(ec->name, name, strlen(name)) == 0)
            return ec;
    return NULL;
}

CC_BUILTIN_CSTR(__builtin_ast_enum_constant_name, 1);
const char *__builtin_ast_enum_constant_name(EnumConstant *ec) {
    return ec ? ec->name : NULL;
}

CC_BUILTIN(__builtin_ast_enum_constant_value, 1);
int64_t __builtin_ast_enum_constant_value(EnumConstant *ec) {
    return ec ? ec->value : 0;
}

CC_BUILTIN_CSTR(__builtin_ast_enum_name, 1);
const char *__builtin_ast_enum_name(Type *e) {
    return __builtin_ast_type_name(e);
}

CC_BUILTIN(__builtin_ast_enum_value_count, 1);
int __builtin_ast_enum_value_count(Type *e) {
    int count = __builtin_ast_enum_count(e);
    return count < 0 ? 0 : count;
}

CC_BUILTIN_CSTR(__builtin_ast_enum_value_name, 2);
const char *__builtin_ast_enum_value_name(Type *e, int index) {
    EnumConstant *ec = __builtin_ast_enum_at(e, index);
    return __builtin_ast_enum_constant_name(ec);
}

CC_BUILTIN(__builtin_ast_enum_value, 2);
int64_t __builtin_ast_enum_value(Type *e, int index) {
    EnumConstant *ec = __builtin_ast_enum_at(e, index);
    return __builtin_ast_enum_constant_value(ec);
}

// ============================================================================
// Struct/Union Member Introspection
// ============================================================================

CC_BUILTIN(__builtin_ast_struct_member_count, 1);
int __builtin_ast_struct_member_count(Type *struct_type) {
    VirtualMachine *vm = __builtin_current_vm;
    (void)vm;
    if (!struct_type)
        return -1;
    if (struct_type->kind != TY_STRUCT && struct_type->kind != TY_UNION)
        return -1;

    int count = 0;
    for (Member *m = type_agg(struct_type)->members; m; m = m->next)
        count++;
    return count;
}

CC_BUILTIN(__builtin_ast_struct_member_at, 2);
Member *__builtin_ast_struct_member_at(Type *struct_type, int index) {
    VirtualMachine *vm = __builtin_current_vm;
    (void)vm;
    if (!struct_type || index < 0)
        return NULL;
    if (struct_type->kind != TY_STRUCT && struct_type->kind != TY_UNION)
        return NULL;

    Member *m = type_agg(struct_type)->members;
    for (int i = 0; i < index && m; i++)
        m = m->next;
    return m;
}

CC_BUILTIN(__builtin_ast_struct_member_find, 2);
Member *__builtin_ast_struct_member_find(Type *struct_type, const char *name) {
    VirtualMachine *vm = __builtin_current_vm;
    (void)vm;
    if (!struct_type || !name)
        return NULL;
    if (struct_type->kind != TY_STRUCT && struct_type->kind != TY_UNION)
        return NULL;

    size_t name_len = strlen(name);
    for (Member *m = type_agg(struct_type)->members; m; m = m->next)
        if (m->name && m->name->len == (int)name_len &&
            strncmp(m->name->loc, name, name_len) == 0)
            return m;
    return NULL;
}

CC_BUILTIN_CSTR(__builtin_ast_member_name, 1);
const char *__builtin_ast_member_name(Member *m) {
    if (!m || !m->name)
        return NULL;

    // Extract string from token into an arena-allocated buffer. Each call
    // must return a stable, distinct pointer (e.g. for callers building a
    // const char *fields[] array across StructMemberAt iterations) --
    // a shared static buffer would alias across calls.
    VirtualMachine *vm     = __builtin_current_vm;
    int             len    = m->name->len;
    char           *buffer = arena_alloc(&vm->compiler.parser_arena, len + 1);
    memcpy(buffer, m->name->loc, len);
    buffer[len] = '\0';
    return buffer;
}

CC_BUILTIN(__builtin_ast_member_type, 1);
Type *__builtin_ast_member_type(Member *m) {
    return m ? m->ty : NULL;
}

CC_BUILTIN(__builtin_ast_member_offset, 1);
int __builtin_ast_member_offset(Member *m) {
    return m ? m->offset : 0;
}

CC_BUILTIN(__builtin_ast_member_is_bitfield, 1);
bool __builtin_ast_member_is_bitfield(Member *m) {
    return m ? m->is_bitfield : false;
}

CC_BUILTIN(__builtin_ast_member_bitfield_width, 1);
int __builtin_ast_member_bitfield_width(Member *m) {
    return (m && m->is_bitfield) ? m->bit_width : 0;
}

// OffsetofChain(ty, "a", "b", ...) — sum of member offsets
// walking nested struct/union members, e.g. offsetof(ty, a.b). Returns -1
// if any name in the chain cannot be resolved.
CC_BUILTIN(__builtin_ast_offsetof_chain, 3);
int64_t __builtin_ast_offsetof_chain(Type *ty, const char **names, int n) {
    if (!ty || !names || n <= 0)
        return -1;

    int64_t total  = 0;
    Type   *cur_ty = ty;
    for (int i = 0; i < n; i++) {
        Member *m = __builtin_ast_struct_member_find(cur_ty, names[i]);
        if (!m)
            return -1;
        total  += m->offset;
        cur_ty  = m->ty;
    }
    return total;
}

// ============================================================================
// Global Symbol Introspection
// ============================================================================

static bool generated_for_other_input(VirtualMachine *vm, const Obj *obj);

// Walks the program's globals, then what earlier comptime runs generated and
// the program does not hold yet. Returns the global called `name`, or the
// `index`th one, and sets *seen to the number passed.
static Obj *walk_globals(VirtualMachine *vm, const char *name, int index,
                         int *seen) {
    Obj *lists[] = {vm->compiler.globals, vm->compiler.comptime.macro_globals};
    Obj *found   = NULL;
    int  count   = 0;
    for (int i = 0; i < 2 && !found; i++) {
        for (Obj *obj = lists[i]; obj && !found; obj = obj->next) {
            if (i == 1 && generated_for_other_input(vm, obj))
                continue;
            // The compiler's string literals are not the program's globals.
            if (obj->is_string_literal)
                continue;
            if (name ? !strcmp(obj->name, name) : count == index)
                found = obj;
            else
                count++;
        }
    }
    if (seen)
        *seen = count;
    return found;
}

CC_BUILTIN(__builtin_ast_find_global, 1);
Obj *__builtin_ast_find_global(const char *name) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !name)
        return NULL;

    Obj *obj = walk_globals(vm, name, -1, NULL);
    if (obj)
        return obj;

    // FindGlobal("name") is a public reflection.h entry point (also
    // used internally by __builtin_ast_var_ref) and runs at comptime
    // *execution* time, so retry once by plain name against the
    // demand-driven declaration index, same as __builtin_ast_find_type/
    // __builtin_ast_var_ref above. Not gated on in_macro_mode here --
    // cc_comptime_resolve_value_name only splices a CDK_OBJECT registration
    // while in_macro_mode is true (see comptime_index_splice,
    // src/cccc/macros.c); CDK_PROTO/CDK_ENUM_CONST have no such restriction.
    if (cc_comptime_resolve_value_name(vm, name, (int)strlen(name)))
        return walk_globals(vm, name, -1, NULL);

    return NULL;
}

CC_BUILTIN(__builtin_ast_global_count, 0);
int __builtin_ast_global_count(void) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return 0;

    int count = 0;
    walk_globals(vm, NULL, -1, &count);
    return count;
}

CC_BUILTIN(__builtin_ast_global_at, 1);
Obj *__builtin_ast_global_at(int index) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || index < 0)
        return NULL;

    return walk_globals(vm, NULL, index, NULL);
}

// The relocation at byte `offset` of a variable's initializer, or NULL.
static Relocation *var_init_reloc(Obj *var, int64_t offset) {
    if (!var || var->is_function)
        return NULL;
    for (Relocation *r = obj_init(var)->rel; r; r = r->next)
        if (r->offset == offset)
            return r;
    return NULL;
}

// The object a relocation names. Its label is that object's name field, which
// tells apart the statics two inputs named alike; a declaration gives way to
// the definition another input has.
static Obj *relocation_target(VirtualMachine *vm, char **label) {
    Obj *named = serialize_find_global(vm, *label), *found = named;
    if (!named || &named->name != label)
        for (found = vm->compiler.globals; found && &found->name != label;
             found = found->next)
            ;
    if (!found || (!found->is_definition && named && named->is_definition &&
                   !named->is_static))
        return named;
    return found;
}

CC_BUILTIN(__builtin_ast_var_init_target, 2);
Obj *__builtin_ast_var_init_target(Obj *var, int64_t offset) {
    VirtualMachine *vm = __builtin_current_vm;
    Relocation     *r  = var_init_reloc(var, offset);
    return vm && r && r->label ? relocation_target(vm, r->label) : NULL;
}

CC_BUILTIN(__builtin_ast_var_init_addend, 2);
int64_t __builtin_ast_var_init_addend(Obj *var, int64_t offset) {
    Relocation *r = var_init_reloc(var, offset);
    return r ? r->addend : 0;
}

// `out` is `void *` for the reason __builtin_ast_node_children gives.
CC_BUILTIN(__builtin_ast_var_init_exprs, 3);
int __builtin_ast_var_init_exprs(Obj *var, void *out, int capacity) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !var || var->is_function)
        return 0;
    Node **expr  = out;
    int    count = cc_var_init_exprs(var, expr, capacity);
    for (int i = 0; i < count && i < capacity; i++)
        cccc_comptime_handle_add(vm, expr[i], CC_H_NODE);
    return count;
}

CC_BUILTIN(__builtin_ast_var_init_int, 4);
bool __builtin_ast_var_init_int(Obj *var, int64_t offset, int size,
                                int64_t *out) {
    if (!var || var->is_function || !var->init_data || !out || offset < 0 ||
        (size != 1 && size != 2 && size != 4 && size != 8) ||
        offset > var->ty->size - size || var_init_reloc(var, offset))
        return false;
    uint64_t v = 0;
    memcpy(&v, var->init_data + offset, (size_t)size);
    // Signed, as stored: the caller knows the field's type.
    int shift = 64 - size * 8;
    *out = (int64_t)(v << shift) >> shift;
    return true;
}

CC_BUILTIN_CSTR(__builtin_ast_obj_name, 1);
const char *__builtin_ast_obj_name(Obj *obj) {
    return obj ? obj->name : NULL;
}

CC_BUILTIN(__builtin_ast_obj_type, 1);
Type *__builtin_ast_obj_type(Obj *obj) {
    return obj ? obj->ty : NULL;
}

CC_BUILTIN(__builtin_ast_obj_is_function, 1);
bool __builtin_ast_obj_is_function(Obj *obj) {
    return obj ? obj->is_function : false;
}

CC_BUILTIN(__builtin_ast_obj_is_definition, 1);
bool __builtin_ast_obj_is_definition(Obj *obj) {
    return obj ? obj->is_definition : false;
}

CC_BUILTIN(__builtin_ast_obj_is_static, 1);
bool __builtin_ast_obj_is_static(Obj *obj) {
    return obj ? obj->is_static : false;
}

// ============================================================================
// Read-only AST accessors. Every one tolerates NULL and a node of the wrong
// kind (NULL/0): comptime code walks trees it did not build.
// ============================================================================

// NK_* values equal ND_* values: tests/host/test_reflection_node_kinds.c.

static Node *ast_list_at(Node *head, int index) {
    if (index < 0)
        return NULL;
    for (; head && index > 0; head = head->next)
        index--;
    return head;
}

static int ast_list_count(Node *head) {
    int n = 0;
    for (; head; head = head->next)
        n++;
    return n;
}

static Node *ast_call_of(Node *n) {
    return n && (n->kind == ND_FUNCALL || n->kind == ND_BLOCK_CALL) ? n : NULL;
}

static bool ast_is_user_local(Obj *o) {
    return !o->is_param && o->name && o->name[0] && o->name[0] != '.' &&
           strcmp(o->name, "__alloca_size__") != 0 &&
           strcmp(o->name, "__va_area__") != 0 &&
           strcmp(o->name, "__static_link") != 0;
}

// Locals chain newest-first; callers want declaration order.
static Obj *ast_local_at(Obj *fn, int index) {
    if (!fn || !fn->is_function || index < 0)
        return NULL;
    int total = 0;
    for (Obj *o = obj_fn(fn)->locals; o; o = o->next)
        total += ast_is_user_local(o);
    int want = total - 1 - index;
    if (want < 0)
        return NULL;
    for (Obj *o = obj_fn(fn)->locals; o; o = o->next)
        if (ast_is_user_local(o) && want-- == 0)
            return o;
    return NULL;
}

static bool ast_is_user_param(Obj *o) {
    return strcmp(o->name, "__static_link") != 0;
}

static Obj *ast_param_at(Obj *fn, int index) {
    if (!fn || !fn->is_function || index < 0)
        return NULL;
    for (Obj *o = obj_fn(fn)->params; o; o = o->next)
        if (ast_is_user_param(o) && index-- == 0)
            return o;
    return NULL;
}

CC_BUILTIN(__builtin_ast_function_body, 1);
Node *__builtin_ast_function_body(Obj *fn) {
    return fn && fn->is_function ? obj_fn(fn)->body : NULL;
}

CC_BUILTIN(__builtin_ast_obj_is_captured, 1);
bool __builtin_ast_obj_is_captured(Obj *obj) {
    return obj ? obj->is_captured : false;
}

CC_BUILTIN(__builtin_ast_obj_is_local, 1);
bool __builtin_ast_obj_is_local(Obj *obj) {
    return obj ? obj->is_local : false;
}

CC_BUILTIN(__builtin_ast_obj_cleanup, 1);
Obj *__builtin_ast_obj_cleanup(Obj *obj) {
    return obj ? obj_attr(obj)->cleanup_fn : NULL;
}

CC_BUILTIN(__builtin_ast_node_decl_count, 1);
int __builtin_ast_node_decl_count(Node *node) {
    return node && node->is_decl_group ? node_ctl(node)->decl_var_count : 0;
}

CC_BUILTIN(__builtin_ast_node_decl_at, 2);
Obj *__builtin_ast_node_decl_at(Node *node, int index) {
    return index >= 0 && index < __builtin_ast_node_decl_count(node)
               ? node_ctl(node)->decl_vars[index]
               : NULL;
}

CC_BUILTIN(__builtin_ast_node_is_decl_group, 1);
bool __builtin_ast_node_is_decl_group(Node *node) {
    return node && node->is_decl_group;
}

CC_BUILTIN(__builtin_ast_call_is_noreturn, 1);
bool __builtin_ast_call_is_noreturn(Node *call) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!call || (call->kind != ND_FUNCALL && call->kind != ND_BLOCK_CALL))
        return false;
    return cc_call_is_noreturn(vm, call);
}

CC_BUILTIN(__builtin_ast_function_parent, 1);
Obj *__builtin_ast_function_parent(Obj *fn) {
    return fn && fn->is_function && fn->is_nested ? obj_fn(fn)->parent_fn
                                                  : NULL;
}

CC_BUILTIN(__builtin_ast_function_param_count, 1);
int __builtin_ast_function_param_count(Obj *fn) {
    int n = 0;
    while (ast_param_at(fn, n))
        n++;
    return n;
}

CC_BUILTIN(__builtin_ast_function_param_at, 2);
Obj *__builtin_ast_function_param_at(Obj *fn, int index) {
    return ast_param_at(fn, index);
}

CC_BUILTIN(__builtin_ast_function_local_count, 1);
int __builtin_ast_function_local_count(Obj *fn) {
    int n = 0;
    if (fn && fn->is_function)
        for (Obj *o = obj_fn(fn)->locals; o; o = o->next)
            n += ast_is_user_local(o);
    return n;
}

CC_BUILTIN(__builtin_ast_function_local_at, 2);
Obj *__builtin_ast_function_local_at(Obj *fn, int index) {
    return ast_local_at(fn, index);
}

CC_BUILTIN(__builtin_ast_obj_next, 1);
Obj *__builtin_ast_obj_next(Obj *obj) {
    return obj ? obj->next : NULL;
}

CC_BUILTIN(__builtin_ast_node_kind, 1);
NodeKind __builtin_ast_node_kind(Node *node) {
    return node ? node->kind : ND_NULL_EXPR;
}

CC_BUILTIN(__builtin_ast_node_type, 1);
Type *__builtin_ast_node_type(Node *node) {
    return node ? node->ty : NULL;
}

CC_BUILTIN(__builtin_ast_node_next, 1);
Node *__builtin_ast_node_next(Node *node) {
    return node ? node->next : NULL;
}

CC_BUILTIN(__builtin_ast_node_lhs, 1);
Node *__builtin_ast_node_lhs(Node *node) {
    return node ? node->lhs : NULL;
}

CC_BUILTIN(__builtin_ast_node_rhs, 1);
Node *__builtin_ast_node_rhs(Node *node) {
    return node ? node->rhs : NULL;
}

CC_BUILTIN(__builtin_ast_node_body, 1);
Node *__builtin_ast_node_body(Node *node) {
    return node && (node->kind == ND_BLOCK || node->kind == ND_STMT_EXPR)
               ? node->body
               : NULL;
}

CC_BUILTIN(__builtin_ast_node_cond, 1);
Node *__builtin_ast_node_cond(Node *node) {
    return node ? node_ctl(node)->cond : NULL;
}

CC_BUILTIN(__builtin_ast_node_then, 1);
Node *__builtin_ast_node_then(Node *node) {
    return node ? node_ctl(node)->then : NULL;
}

CC_BUILTIN(__builtin_ast_node_else, 1);
Node *__builtin_ast_node_else(Node *node) {
    return node ? node_ctl(node)->els : NULL;
}

CC_BUILTIN(__builtin_ast_node_init, 1);
Node *__builtin_ast_node_init(Node *node) {
    return node ? node_ctl(node)->init : NULL;
}

CC_BUILTIN(__builtin_ast_node_inc, 1);
Node *__builtin_ast_node_inc(Node *node) {
    return node ? node_ctl(node)->inc : NULL;
}

// Node setters. Each one marks the tree dirty, so a pass that edits the body
// in place gets it retyped, its labels bound and its address-taken locals
// marked as for a returned body. Types above a changed node are not
// recomputed: replace a node with one of the same type.
static void node_set_check(VirtualMachine *vm, Node *node, Node *child,
                           const char *what) {
    if (!node)
        reflect_link_error(vm, arena_format(vm, "%s: node is NULL", what));
    if (child && node_reaches(child, node))
        reflect_link_error(
            vm, arena_format(vm,
                             "%s: the new node would contain its parent; "
                             "copy the node with CopyNode",
                             what));
    vm->compiler.body_edited = true;
}

CC_BUILTIN(__builtin_ast_node_set_lhs, 2);
void __builtin_ast_node_set_lhs(Node *node, Node *lhs) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    reflect_require(vm, lhs, "NodeSetLhs: operand");
    node_set_check(vm, node, lhs, "NodeSetLhs");
    add_type(vm, lhs);
    node->lhs = lhs;
}

CC_BUILTIN(__builtin_ast_node_set_rhs, 2);
void __builtin_ast_node_set_rhs(Node *node, Node *rhs) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    reflect_require(vm, rhs, "NodeSetRhs: operand");
    node_set_check(vm, node, rhs, "NodeSetRhs");
    add_type(vm, rhs);
    node->rhs = rhs;
}

CC_BUILTIN(__builtin_ast_node_set_body, 2);
void __builtin_ast_node_set_body(Node *node, Node *body) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    node_set_check(vm, node, body, "NodeSetBody");
    if (node->kind != ND_BLOCK && node->kind != ND_STMT_EXPR)
        reflect_link_error(vm, "NodeSetBody: node is not a block or a "
                               "statement expression");
    add_type(vm, body);
    node->body = body;
}

CC_BUILTIN(__builtin_ast_node_set_next, 2);
void __builtin_ast_node_set_next(Node *node, Node *next) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    node_set_check(vm, node, next, "NodeSetNext");
    add_type(vm, next);
    node->next = next;
}

#define NODE_CTL_SETTER(name, builtin, field, what)                            \
    CC_BUILTIN(builtin, 2);                                                    \
    void builtin(Node *node, Node *child) {                                    \
        VirtualMachine *vm = __builtin_current_vm;                             \
        if (!vm)                                                               \
            return;                                                            \
        node_set_check(vm, node, child, what);                                 \
        add_type(vm, child);                                                   \
        if (child || node_ctl(node)->field)                                    \
            node_ctl_mut(vm, node)->field = child;                             \
    }
NODE_CTL_SETTER(cond, __builtin_ast_node_set_cond, cond, "NodeSetCond")
NODE_CTL_SETTER(then, __builtin_ast_node_set_then, then, "NodeSetThen")
NODE_CTL_SETTER(else, __builtin_ast_node_set_else, els, "NodeSetElse")
NODE_CTL_SETTER(init, __builtin_ast_node_set_init, init, "NodeSetInit")
NODE_CTL_SETTER(inc, __builtin_ast_node_set_inc, inc, "NodeSetInc")

// Overwrites `old` with a copy of `new_node`, so every reference to `old`
// sees the replacement. `old` keeps its place in its list.
CC_BUILTIN(__builtin_ast_replace_node, 2);
void __builtin_ast_replace_node(Node *old, Node *new_node) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    reflect_require(vm, old, "ReplaceNode: old node");
    reflect_require(vm, new_node, "ReplaceNode: new node");
    node_set_check(vm, old, new_node, "ReplaceNode");
    add_type(vm, new_node);
    Node   *next = old->next;
    uint8_t link = old->list_link;
    node_assign(vm, old, new_node);
    old->next      = next;
    old->list_link = link;
}

CC_BUILTIN(__builtin_ast_call_set_arg, 3);
void __builtin_ast_call_set_arg(Node *call, int index, Node *arg) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    reflect_require(vm, call, "CallSetArg: call");
    reflect_require(vm, arg, "CallSetArg: argument");
    call = ast_call_of(call);
    if (!call)
        reflect_link_error(vm, "CallSetArg: node is not a call");
    Type *fn_ty = call->kind == ND_BLOCK_CALL ? call->lhs->ty
                                              : call_fn_type(call->lhs);
    if (!fn_ty)
        reflect_link_error(vm, "CallSetArg: callee is not a function");
    node_set_check(vm, call, arg, "CallSetArg");

    Node *prev = NULL, *old = call->args;
    for (int i = 0; i < index && old; i++, old = old->next)
        prev = old;
    if (index < 0 || !old)
        reflect_link_error(vm, "CallSetArg: argument index out of range");

    add_type(vm, arg);
    CallCheck cc;
    call_check_begin(&cc, fn_ty);
    for (int i = 0; i < index && cc.param_ty; i++, cc.index++)
        cc.param_ty = cc.param_ty->next;
    arg = call_check_arg(vm, &cc, arg, call->tok);
    if (!arg)
        return;
    if (arg != old) {
        reflect_link(vm, arg);
        arg->next = old->next;
        if (prev)
            prev->next = arg;
        else
            call->args = arg;
    }
}

CC_BUILTIN(__builtin_ast_block_count, 1);
int __builtin_ast_block_count(Node *block) {
    return ast_list_count(__builtin_ast_node_body(block));
}

CC_BUILTIN(__builtin_ast_block_at, 2);
Node *__builtin_ast_block_at(Node *block, int index) {
    return ast_list_at(__builtin_ast_node_body(block), index);
}

CC_BUILTIN(__builtin_ast_call_callee, 1);
Node *__builtin_ast_call_callee(Node *call) {
    call = ast_call_of(call);
    return call ? call->lhs : NULL;
}

CC_BUILTIN(__builtin_ast_call_arg_count, 1);
int __builtin_ast_call_arg_count(Node *call) {
    call = ast_call_of(call);
    return call ? ast_list_count(call->args) : 0;
}

CC_BUILTIN(__builtin_ast_call_arg_at, 2);
Node *__builtin_ast_call_arg_at(Node *call, int index) {
    call = ast_call_of(call);
    return call ? ast_list_at(call->args, index) : NULL;
}

CC_BUILTIN(__builtin_ast_node_int_value, 1);
long long __builtin_ast_node_int_value(Node *node) {
    return node && node->kind == ND_NUM && !is_flonum(node->ty) ? node->val : 0;
}

CC_BUILTIN_DOUBLE(__builtin_ast_node_float_value, 1);
double __builtin_ast_node_float_value(Node *node) {
    return node && node->kind == ND_NUM && is_flonum(node->ty)
               ? (double)node_lit(node)->fval
               : 0.0;
}

CC_BUILTIN(__builtin_ast_node_var_obj, 1);
Obj *__builtin_ast_node_var_obj(Node *node) {
    return node && (node->kind == ND_VAR || node->kind == ND_MEMZERO)
               ? node->var
               : NULL;
}

CC_BUILTIN(__builtin_ast_node_child_count, 1);
int __builtin_ast_node_child_count(Node *node) {
    return node ? node_child_list(node, NULL, 0) : 0;
}

// `out` is `void *` to the comptime prototype, which would otherwise have its
// elements checked as handles on the way in.
CC_BUILTIN(__builtin_ast_node_children, 3);
int __builtin_ast_node_children(Node *node, void *out, int capacity) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !node)
        return 0;
    Node **kid   = out;
    int    count = node_child_list(node, kid, capacity);
    for (int i = 0; i < count && i < capacity; i++)
        cccc_comptime_handle_add(vm, kid[i], CC_H_NODE);
    return count;
}

CC_BUILTIN(__builtin_ast_node_child_at, 2);
Node *__builtin_ast_node_child_at(Node *node, int index) {
    return node && index >= 0 ? node_child_at(node, index) : NULL;
}

// Attribute arguments name parameters and members before any body exists, so
// they are told apart by position and name.
CC_BUILTIN(__builtin_ast_node_param_index, 1);
int __builtin_ast_node_param_index(Node *node) {
    return node && node->kind == ND_VAR && node->var->is_proto_param
               ? (int)node->var->offset
               : -1;
}

CC_BUILTIN_CSTR(__builtin_ast_node_sibling_name, 1);
const char *__builtin_ast_node_sibling_name(Node *node) {
    return node && node->kind == ND_VAR && node->var->is_proto_param &&
                   node->var->offset < 0
               ? node->var->name
               : NULL;
}

CC_BUILTIN(__builtin_ast_node_region, 2);
int __builtin_ast_node_region(Node *node, const char *name) {
    return node && name && cc_region_on(node->tok, name);
}

CC_BUILTIN(__builtin_ast_obj_region, 2);
int __builtin_ast_obj_region(Obj *obj, const char *name) {
    return obj && name && cc_region_on(obj->tok, name);
}

CC_BUILTIN(__builtin_ast_token_from_system_macro, 1);
int __builtin_ast_token_from_system_macro(Token *tok) {
    return tok && tok->file && tok->file->is_system_header &&
           cc_token_used_in(tok) != tok->file;
}

CC_BUILTIN(__builtin_ast_type_in_system_header, 1);
int __builtin_ast_type_in_system_header(Type *ty) {
    Token *name = ty ? type_agg(ty)->typedef_name : NULL;
    return name && name->file && name->file->is_system_header;
}

CC_BUILTIN(__builtin_ast_obj_in_system_header, 1);
int __builtin_ast_obj_in_system_header(Obj *obj) {
    if (obj && !obj->tok)
        return obj->is_function; // what __builtin_memset and its like call
    return obj && obj->tok->file && obj->tok->file->is_system_header;
}

CC_BUILTIN(__builtin_ast_obj_is_compound_literal, 1);
int __builtin_ast_obj_is_compound_literal(Obj *obj) {
    return obj && obj->is_compound_literal;
}

CC_BUILTIN(__builtin_ast_node_is_constant, 1);
int __builtin_ast_node_is_constant(Node *node) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !node)
        return 0;
    add_type(vm, node);
    return !is_dependent(node->ty) && cc_is_const_expr(vm, node);
}

CC_BUILTIN(__builtin_ast_node_is_explicit_cast, 1);
int __builtin_ast_node_is_explicit_cast(Node *node) {
    return node && node->kind == ND_CAST && node->is_explicit_cast;
}

CC_BUILTIN(__builtin_ast_node_is_rmw_address, 1);
int __builtin_ast_node_is_rmw_address(Node *node) {
    return node && node->kind == ND_ADDR && node->rmw_addr_feeds_temp;
}

CC_BUILTIN(__builtin_ast_node_member, 1);
Member *__builtin_ast_node_member(Node *node) {
    return node && node->kind == ND_MEMBER ? node->member : NULL;
}

// A switch's cases are prepended as they are parsed: the chain is newest-first.
static int ast_switch_case_total(Node *sw) {
    int n = 0;
    if (sw && sw->kind == ND_SWITCH)
        for (Node *c = node_ctl(sw)->case_next; c; c = node_ctl(c)->case_next)
            n++;
    return n;
}

CC_BUILTIN(__builtin_ast_switch_case_count, 1);
int __builtin_ast_switch_case_count(Node *sw) {
    return ast_switch_case_total(sw);
}

CC_BUILTIN(__builtin_ast_switch_case_at, 2);
Node *__builtin_ast_switch_case_at(Node *sw, int index) {
    int want = ast_switch_case_total(sw) - 1 - index;
    if (index < 0 || want < 0)
        return NULL;
    Node *c = node_ctl(sw)->case_next;
    for (; c && want > 0; want--)
        c = node_ctl(c)->case_next;
    return c;
}

CC_BUILTIN(__builtin_ast_switch_default, 1);
Node *__builtin_ast_switch_default(Node *sw) {
    return sw && sw->kind == ND_SWITCH ? node_ctl(sw)->default_case : NULL;
}

CC_BUILTIN(__builtin_ast_case_begin, 1);
long long __builtin_ast_case_begin(Node *node) {
    return node && node->kind == ND_CASE ? node_ctl(node)->begin : 0;
}

CC_BUILTIN(__builtin_ast_case_end, 1);
long long __builtin_ast_case_end(Node *node) {
    return node && node->kind == ND_CASE ? node_ctl(node)->end : 0;
}

CC_BUILTIN(__builtin_ast_case_body, 1);
Node *__builtin_ast_case_body(Node *node) {
    return node && node->kind == ND_CASE ? node->lhs : NULL;
}

CC_BUILTIN_CSTR(__builtin_ast_macro_call_name, 1);
const char *__builtin_ast_macro_call_name(Node *node) {
    return node && node->kind == ND_MACRO_CALL ? node_misc(node)->macro_name
                                               : NULL;
}

CC_BUILTIN(__builtin_ast_macro_call_arg_count, 1);
int __builtin_ast_macro_call_arg_count(Node *node) {
    return node && node->kind == ND_MACRO_CALL
               ? node_misc(node)->macro_arg_count
               : 0;
}

CC_BUILTIN(__builtin_ast_macro_call_arg_at, 2);
Node *__builtin_ast_macro_call_arg_at(Node *node, int index) {
    return node && node->kind == ND_MACRO_CALL ? ast_list_at(node->args, index)
                                               : NULL;
}

CC_BUILTIN(__builtin_ast_node_strip_implicit, 1);
Node *__builtin_ast_node_strip_implicit(Node *node) {
    while (node) {
        if (node->kind == ND_CAST && !node->is_explicit_cast && node->lhs)
            node = node->lhs;
        else
            break;
    }
    return node;
}

// Jumps and labels.

CC_BUILTIN_CSTR(__builtin_ast_label_name, 1);
const char *__builtin_ast_label_name(Node *node) {
    return node && (node->kind == ND_GOTO || node->kind == ND_LABEL ||
                    node->kind == ND_LABEL_VAL)
               ? node_ctl(node)->label
               : NULL;
}

// Public AST_JUMP_* is JumpKind + 1.
CC_BUILTIN(__builtin_ast_goto_jump_kind, 1);
int __builtin_ast_goto_jump_kind(Node *node) {
    return node && node->kind == ND_GOTO ? node->jump_kind + 1 : 0;
}

// Atomics. Orders are the __ATOMIC_* values; the node stores order + 1, with
// 0 meaning none recorded, which is seq_cst.

static bool ast_is_atomic(Node *node) {
    return node && (node->kind == ND_CAS || node->kind == ND_EXCH ||
                    node->kind == ND_ALOAD || node->kind == ND_ASTORE);
}

static int ast_atomic_order(uint8_t stored) {
    return stored ? stored - 1 : 5;
}

CC_BUILTIN(__builtin_ast_atomic_order, 1);
int __builtin_ast_atomic_order(Node *node) {
    return ast_is_atomic(node) ? ast_atomic_order(node->atomic_mo) : -1;
}

CC_BUILTIN(__builtin_ast_atomic_fail_order, 1);
int __builtin_ast_atomic_fail_order(Node *node) {
    return node && node->kind == ND_CAS ? ast_atomic_order(node->atomic_mo_fail)
                                        : -1;
}

CC_BUILTIN(__builtin_ast_atomic_is_weak, 1);
bool __builtin_ast_atomic_is_weak(Node *node) {
    return node && node->kind == ND_CAS && node->atomic_weak;
}

CC_BUILTIN(__builtin_ast_cas_addr, 1);
Node *__builtin_ast_cas_addr(Node *node) {
    return node && node->kind == ND_CAS ? node_atom(node)->cas_addr : NULL;
}

CC_BUILTIN(__builtin_ast_cas_expected, 1);
Node *__builtin_ast_cas_expected(Node *node) {
    return node && node->kind == ND_CAS ? node_atom(node)->cas_old : NULL;
}

CC_BUILTIN(__builtin_ast_cas_desired, 1);
Node *__builtin_ast_cas_desired(Node *node) {
    return node && node->kind == ND_CAS ? node_atom(node)->cas_new : NULL;
}

CC_BUILTIN(__builtin_ast_vector_op, 1);
NodeKind __builtin_ast_vector_op(Node *node) {
    return node && node->kind == ND_VECTOR_OP && node->val < VECTOR_SHUFFLE
               ? (NodeKind)node->val
               : ND_NULL_EXPR;
}

CC_BUILTIN(__builtin_ast_fence_is_signal, 1);
bool __builtin_ast_fence_is_signal(Node *node) {
    return node && node->kind == ND_FENCE && node->val == 1;
}

// Bit operations and checked arithmetic. Public AST_BITOP_* and
// AST_OVERFLOW_* are the parser's selector + 1: 0 is not this kind.

CC_BUILTIN(__builtin_ast_bitop_op, 1);
int __builtin_ast_bitop_op(Node *node) {
    return node && node->kind == ND_BITOP ? (int)(node->val >> 8) + 1 : 0;
}

// BSWAP records bytes, popcount/parity record nothing.
CC_BUILTIN(__builtin_ast_bitop_width, 1);
int __builtin_ast_bitop_width(Node *node) {
    if (!node || node->kind != ND_BITOP)
        return 0;
    int op = (int)(node->val >> 8), width = (int)(node->val & 0xff);
    return op == 5 ? width * 8 : width;
}

CC_BUILTIN(__builtin_ast_overflow_op, 1);
int __builtin_ast_overflow_op(Node *node) {
    return node && node->kind == ND_OVERFLOW_ARITH ? (int)node->val + 1 : 0;
}

CC_BUILTIN(__builtin_ast_overflow_result_ptr, 1);
Node *__builtin_ast_overflow_result_ptr(Node *node) {
    return node && node->kind == ND_OVERFLOW_ARITH ? node_atom(node)->cas_addr
                                                   : NULL;
}

CC_BUILTIN(__builtin_attr_target_kind, 1);
int __builtin_attr_target_kind(AttrTarget *target) {
    return target ? target->kind : 0;
}

CC_BUILTIN_CSTR(__builtin_attr_target_name, 1);
const char *__builtin_attr_target_name(AttrTarget *target) {
    return target ? target->name : NULL;
}

CC_BUILTIN_CSTR(__builtin_attr_target_namespace, 1);
const char *__builtin_attr_target_namespace(AttrTarget *target) {
    return target ? target->attr_ns : NULL;
}

CC_BUILTIN_CSTR(__builtin_attr_target_spelling, 1);
const char *__builtin_attr_target_spelling(AttrTarget *target) {
    return target ? target->attr_name : NULL;
}

CC_BUILTIN(__builtin_attr_target_type, 1);
Type *__builtin_attr_target_type(AttrTarget *target) {
    return target ? target->ty : NULL;
}

CC_BUILTIN(__builtin_attr_target_obj, 1);
Obj *__builtin_attr_target_obj(AttrTarget *target) {
    return target ? target->obj : NULL;
}

CC_BUILTIN(__builtin_attr_target_token, 1);
Token *__builtin_attr_target_token(AttrTarget *target) {
    VirtualMachine *vm = __builtin_current_vm;
    return vm && target ? cc_one_token_list(vm, target->tok) : NULL;
}

CC_BUILTIN(__builtin_attr_target_tokens, 1);
Token *__builtin_attr_target_tokens(AttrTarget *target) {
    return target ? target->raw : NULL;
}

CC_BUILTIN(__builtin_attr_target_member, 1);
Member *__builtin_attr_target_member(AttrTarget *target) {
    return target ? target->mem : NULL;
}

CC_BUILTIN(__builtin_attr_target_owner, 1);
Type *__builtin_attr_target_owner(AttrTarget *target) {
    return target ? target->owner : NULL;
}

CC_BUILTIN(__builtin_attr_target_param, 1);
Type *__builtin_attr_target_param(AttrTarget *target) {
    return target && target->kind == ATTR_TARGET_PARAM ? target->ty : NULL;
}

CC_BUILTIN(__builtin_attr_target_param_index, 1);
int __builtin_attr_target_param_index(AttrTarget *target) {
    return target && target->kind == ATTR_TARGET_PARAM ? target->param_index
                                                       : -1;
}

// ============================================================================
// Member and parameter attributes
// ============================================================================

static CustomAttrUse *attr_list_nth(CustomAttrUse *use, int index) {
    if (index < 0)
        return NULL;
    for (int i = 0; i < index && use; i++)
        use = use->next;
    return use;
}

// First use of `name` in the list.
static CustomAttrUse *attr_list_find(CustomAttrUse *use, const char *name) {
    if (!name)
        return NULL;
    for (; use; use = use->next)
        if (!strcmp(use->name, name))
            return use;
    return NULL;
}

static CustomAttrUse *member_attrs(Member *m) {
    return m ? m->custom_attrs : NULL;
}

static CustomAttrUse *param_attrs(Type *p) {
    return p ? type_attrs(p)->custom_attrs : NULL;
}

static int attr_list_count(CustomAttrUse *use) {
    int n = 0;
    for (; use; use = use->next)
        n++;
    return n;
}

static Node *attr_use_arg(CustomAttrUse *use, int index) {
    if (!use || index < 0 || index >= use->arg_count)
        return NULL;
    Node *arg = use->args;
    for (int i = 0; i < index && arg; i++)
        arg = arg->next;
    return arg;
}

CC_BUILTIN(__builtin_ast_member_has_attr, 2);
int __builtin_ast_member_has_attr(Member *m, const char *name) {
    return attr_list_find(member_attrs(m), name) != NULL;
}

CC_BUILTIN(__builtin_ast_member_attr_arg_count, 2);
int __builtin_ast_member_attr_arg_count(Member *m, const char *name) {
    CustomAttrUse *use = attr_list_find(member_attrs(m), name);
    return use ? use->arg_count : -1;
}

CC_BUILTIN(__builtin_ast_member_attr_arg, 3);
Node *__builtin_ast_member_attr_arg(Member *m, const char *name, int index) {
    return attr_use_arg(attr_list_find(member_attrs(m), name), index);
}

CC_BUILTIN(__builtin_ast_member_default, 1);
Node *__builtin_ast_member_default(Member *m) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !m)
        return NULL;
    if (!vm->compiler.current_fn)
        reflect_link_error(vm, "MemberDefault: needs a function being built, "
                               "inside WithFn");
    return cc_member_default_value(vm, m, vm->compiler.comptime.macro_call_tok);
}

CC_BUILTIN(__builtin_ast_member_attr_count, 1);
int __builtin_ast_member_attr_count(Member *m) {
    return attr_list_count(member_attrs(m));
}

CC_BUILTIN_CSTR(__builtin_ast_member_attr_name_at, 2);
const char *__builtin_ast_member_attr_name_at(Member *m, int index) {
    CustomAttrUse *use = attr_list_nth(member_attrs(m), index);
    return use ? use->name : NULL;
}

CC_BUILTIN(__builtin_ast_member_attr_arg_count_at, 2);
int __builtin_ast_member_attr_arg_count_at(Member *m, int index) {
    CustomAttrUse *use = attr_list_nth(member_attrs(m), index);
    return use ? use->arg_count : -1;
}

CC_BUILTIN(__builtin_ast_member_attr_arg_at, 3);
Node *__builtin_ast_member_attr_arg_at(Member *m, int index, int arg) {
    return attr_use_arg(attr_list_nth(member_attrs(m), index), arg);
}

CC_BUILTIN(__builtin_ast_param_has_attr, 2);
int __builtin_ast_param_has_attr(Type *p, const char *name) {
    return attr_list_find(param_attrs(p), name) != NULL;
}

CC_BUILTIN(__builtin_ast_param_attr_arg_count, 2);
int __builtin_ast_param_attr_arg_count(Type *p, const char *name) {
    CustomAttrUse *use = attr_list_find(param_attrs(p), name);
    return use ? use->arg_count : -1;
}

CC_BUILTIN(__builtin_ast_param_attr_arg, 3);
Node *__builtin_ast_param_attr_arg(Type *p, const char *name, int index) {
    return attr_use_arg(attr_list_find(param_attrs(p), name), index);
}

CC_BUILTIN(__builtin_ast_param_array_bound, 1);
Node *__builtin_ast_param_array_bound(Type *p) {
    return p && p->kind == TY_PTR ? type_arr(p)->param_bound : NULL;
}

static CustomAttrUse *fn_attrs(Obj *fn) {
    return fn && fn->is_function ? obj_fn(fn)->custom_attrs : NULL;
}

CC_BUILTIN(__builtin_ast_function_has_attr, 2);
int __builtin_ast_function_has_attr(Obj *fn, const char *name) {
    return attr_list_find(fn_attrs(fn), name) != NULL;
}

CC_BUILTIN(__builtin_ast_function_attr_arg_count, 2);
int __builtin_ast_function_attr_arg_count(Obj *fn, const char *name) {
    CustomAttrUse *use = attr_list_find(fn_attrs(fn), name);
    return use ? use->arg_count : -1;
}

CC_BUILTIN(__builtin_ast_function_attr_arg, 3);
Node *__builtin_ast_function_attr_arg(Obj *fn, const char *name, int index) {
    return attr_use_arg(attr_list_find(fn_attrs(fn), name), index);
}

CC_BUILTIN(__builtin_ast_param_attr_count, 1);
int __builtin_ast_param_attr_count(Type *p) {
    return attr_list_count(param_attrs(p));
}

CC_BUILTIN_CSTR(__builtin_ast_param_attr_name_at, 2);
const char *__builtin_ast_param_attr_name_at(Type *p, int index) {
    CustomAttrUse *use = attr_list_nth(param_attrs(p), index);
    return use ? use->name : NULL;
}

CC_BUILTIN(__builtin_ast_param_attr_arg_count_at, 2);
int __builtin_ast_param_attr_arg_count_at(Type *p, int index) {
    CustomAttrUse *use = attr_list_nth(param_attrs(p), index);
    return use ? use->arg_count : -1;
}

CC_BUILTIN(__builtin_ast_param_attr_arg_at, 3);
Node *__builtin_ast_param_attr_arg_at(Type *p, int index, int arg) {
    return attr_use_arg(attr_list_nth(param_attrs(p), index), arg);
}

// ============================================================================
// AST Node Construction - Helper
// ============================================================================

static Node *alloc_node(VirtualMachine *vm, NodeKind kind) {
    Node *node = arena_alloc(&vm->compiler.parser_arena, sizeof(Node));
    memset(node, 0, sizeof(Node));
    node->kind = kind;
    node->tok  = vm ? vm->compiler.comptime.macro_call_tok : NULL;
    return node;
}

// A reference to `var` that bypasses name lookup.
Node *cc_ast_var_node(VirtualMachine *vm, Obj *var) {
    Node *n = alloc_node(vm, ND_VAR);
    n->var  = var;
    n->ty   = var->ty;
    return n;
}

// ============================================================================
// AST Node Construction - Literals
// ============================================================================

CC_BUILTIN(__builtin_ast_int_literal, 1);
Node *__builtin_ast_int_literal(int64_t value) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;

    Node *node = alloc_node(vm, ND_NUM);
    node->val  = value;
    node->ty   = ty_long;
    return node;
}

CC_BUILTIN(__builtin_ast_float_literal, 1);
Node *__builtin_ast_float_literal(double value) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;

    Node *node = alloc_node(vm, ND_NUM);
    node_lit_mut(vm, node)->fval = value;
    node->ty   = ty_double;
    return node;
}

CC_BUILTIN_CSTR(__builtin_ast_string_literal_value, 1);
const char *__builtin_ast_string_literal_value(Node *node) {
    while (node && node->kind == ND_CAST)
        node = node->lhs;
    if (!node || node->kind != ND_VAR || !node->var ||
        !node->var->is_string_literal)
        return NULL;
    return (const char *)node->var->init_data;
}

CC_BUILTIN(__builtin_ast_const_int_value, 2);
bool __builtin_ast_const_int_value(Node *node, int64_t *out) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !node || !out)
        return false;
    add_type(vm, node);
    if (!node->ty || !is_integer(node->ty) || !cc_is_const_expr(vm, node))
        return false;
    *out = cc_eval(vm, node);
    return true;
}

CC_BUILTIN(__builtin_ast_const_uint_value, 2);
bool __builtin_ast_const_uint_value(Node *node, uint64_t *out) {
    int64_t v;
    if (!__builtin_ast_const_int_value(node, &v))
        return false;
    if (v < 0 && !node->ty->is_unsigned)
        return false;
    *out = (uint64_t)v;
    return true;
}

CC_BUILTIN(__builtin_ast_string_literal, 1);
Node *__builtin_ast_string_literal(const char *str) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, str, "MakeStringLiteral: string");

    int len = strlen(str);

    // Create type for the string
    Type *ty = array_of(vm, ty_char, len + 1);

    // Create an anonymous global variable for the string
    Obj *var = reflect_new_anon_gvar(vm, ty);
    // the only other producer of an is_string_literal anon global is
    // new_string_literal() (parse.c), for a literal written directly in
    // source. This is the reflection API's programmatic equivalent -- same
    // contract (raw string bytes in init_data), so it needs the same flag,
    // or the serializer's `--lowered` path (which doesn't run the
    // -m/a native build-only rename_anon_globals pre-pass) treats it as an
    // unrecognized dotted name instead of inlining it as string text.
    var->is_string_literal = true;

    // Allocate space in the data segment and copy the string data
    // This is critical: we must place the data in the segment NOW,
    // not just set init_data (which is only used during initial emit_program)
    long long offset = vm->data_ptr - vm->data_seg;
    offset           = (offset + 7) & ~7; // Align to 8 bytes
    vm->data_ptr     = vm->data_seg + offset;
    if (vm_data_ensure(vm, (long long)(len + 1)) != 0)
        error("codegen: data segment overflow (limit: %d bytes)",
              vm->poolsize_max);

    var->offset    = offset;
    var->init_data = (char *)vm->data_ptr; // Point directly to data segment

    // Copy string to data segment
    memcpy(vm->data_ptr, str, len + 1);
    vm->data_ptr += len + 1;

    // Create a variable reference node
    Node *node = alloc_node(vm, ND_VAR);
    node->var  = var;
    node->ty   = ty;
    return node;
}

// names reflection.h's Memcpy/Strlen/Strcmp macros can resolve
// to, and the real host header that declares each. reflection.h itself
// #includes <string.h> (so these macros work without the TU writing its own
// #include); the comptime pass parses that #include for real, leaving a genuine Obj in scope whose token
// names CCCC's own bundled include/string.h -- never a captured user
// #include, so auto-capture has nothing to replay for it. var_ref_lookup()
// below registers it centrally (vm->compiler.synth_libc_decls, emitted by
// serialize_synth_libc_includes in src/core/serialize_program.c).
static const struct {
    const char *name;
    const char *header;
} synth_libc_headers[] = {
    {"memcpy", "string.h"}, {"memmove", "string.h"}, {"memcmp", "string.h"},
    {"strlen", "string.h"}, {"strcmp", "string.h"},
};

static void register_synth_libc_call(VirtualMachine *vm, Obj *obj) {
    if (!obj || !obj->is_function)
        return;
    // A program's own file-scope declaration of one of these five names
    // (however unusual -- shadowing a libc name is legal C, more so
    // `static`) is a real, command-line-input Obj with its own token: it
    // needs no synthesized #include at all, and forcing one in would
    // collide with its own, possibly incompatible signature (e.g. a
    // 'static declaration follows non-static declaration' error once
    // <string.h>'s real prototype is also in scope). Only register an Obj
    // that is NOT written in one of the user's own command-line input
    // files -- CCCC's own synthesized (no token) or bundled-header-sourced
    // (reflection.h's internal #include <string.h>) shapes both pass this.
    if (obj->tok && obj->tok->file &&
        cc_file_is_command_line_input(vm, obj->tok->file->name))
        return;
    const char *header = NULL;
    for (size_t i = 0;
         i < sizeof(synth_libc_headers) / sizeof(synth_libc_headers[0]); i++) {
        if (!strcmp(obj->name, synth_libc_headers[i].name)) {
            header = synth_libc_headers[i].header;
            break;
        }
    }
    if (!header)
        return;

    SynthLibcDeclArray *reg = &vm->compiler.synth_libc_decls;
    for (int i = 0; i < reg->len; i++)
        if (reg->data[i].obj == obj)
            return; // already registered

    if (reg->len == reg->capacity) {
        int            new_capacity = reg->capacity ? reg->capacity * 2 : 8;
        SynthLibcDecl *new_data     = arena_alloc(
            &vm->compiler.parser_arena, sizeof(SynthLibcDecl) * new_capacity);
        if (reg->data)
            memcpy(new_data, reg->data, sizeof(SynthLibcDecl) * reg->len);
        reg->data     = new_data;
        reg->capacity = new_capacity;
    }
    reg->data[reg->len++] = (SynthLibcDecl){.obj = obj, .header = header};
}

// Scope-then-globals lookup behind __builtin_ast_var_ref. Factored out so
// it can be retried once after a demand-driven splice attempt.
static Node *scope_ref(VirtualMachine *vm, const char *name, size_t name_len) {
    for (Scope *sc = vm->compiler.scope; sc; sc = sc->next) {
        for (VarScopeNode *node = sc->vars; node; node = node->next) {
            if (node->name_len == (int)name_len &&
                strncmp(node->name, name, name_len) == 0) {
                if (node->var) {
                    Obj *var = node->var;
                    // The comptime program's globals are not the runtime's.
                    if (!var->is_local && !var->is_function &&
                        var->is_macro_program_global) {
                        if (var->is_definition)
                            continue;
                        if (vm->compiler.comptime.in_preparse_calls &&
                            vm->compiler.runtime_file_scope)
                            var = cc_declare_runtime_extern(vm, var);
                    }
                    var->is_used = true;
                    register_synth_libc_call(vm, var);
                    Node *n = alloc_node(vm, ND_VAR);
                    n->var  = var;
                    n->ty   = var->ty;
                    return n;
                }
                if (node->enum_ty) {
                    Node *n = alloc_node(vm, ND_NUM);
                    n->val  = node->enum_val;
                    if (node->enum_ty->enum_members_are_int) {
                        n->ty             = ty_int;
                        n->enum_source_ty = node->enum_ty;
                    } else {
                        n->ty = node->enum_ty;
                    }
                    return n;
                }
            }
        }
    }

    return NULL;
}

static Node *var_ref_lookup(VirtualMachine *vm, const char *name,
                            size_t name_len) {
    Node *scoped = scope_ref(vm, name, name_len);
    if (scoped)
        return scoped;

    // Also check globals
    Obj *global = __builtin_ast_find_global(name);
    // A reload's calls see the running program, whose statics may be another
    // file's: the declaration index finds the file's own, as in a build.
    if (global && cc_tooling(vm)->reload_file_scope_calls && global->is_static &&
        !global->is_function && !obj_fn(global)->gen_site)
        global = NULL;
    if (global) {
        global->is_used = true;
        register_synth_libc_call(vm, global);
        Node *n = alloc_node(vm, ND_VAR);
        n->var  = global;
        n->ty   = global->ty;
        return n;
    }

    // Looking for a global may have spliced in an enum constant.
    return scope_ref(vm, name, name_len);
}

// The node may land anywhere, so a function it names is compiled either way.
static Node *built_reference(VirtualMachine *vm, Node *n) {
    if (n->kind != ND_VAR || !n->var || !n->var->is_function)
        return n;
    if (vm->compiler.liveness_known)
        cc_mark_live(vm, n->var);
    else
        n->var->is_root = true;
    return n;
}

CC_BUILTIN(__builtin_ast_var_ref, 1);
Node *__builtin_ast_var_ref(const char *name) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !name)
        return NULL;

    size_t name_len = strlen(name);
    Node  *n        = var_ref_lookup(vm, name, name_len);
    if (n)
        return built_reference(vm, n);

    // VarRef("name") (and similar reflection lookups) run at comptime
    // *execution* time -- there is no identifier token to intercept on a
    // miss the way primary()'s hook does during the comptime *parse*, so
    // retry once here by plain name against the same demand-driven
    // declaration index instead. Not gated on in_macro_mode -- see
    // __builtin_ast_find_global above.
    if (cc_comptime_resolve_value_name(vm, name, (int)name_len))
        n = var_ref_lookup(vm, name, name_len);
    if (n)
        return built_reference(vm, n);

    if (vm->compiler.comptime.in_preparse_calls && vm->compiler.comptime.macro_call_tok &&
        cc_comptime_names_internal_object(vm, name))
        error_tok(vm, cc_comptime_site_tok(vm),
                  "MakeVarRef: '%s' is static or constexpr in another input",
                  name);
    builtin_error(vm,
                  "MakeVarRef: unknown variable '%s'; use FindGlobal(name) to "
                  "probe for an optional global",
                  name);
}

CC_BUILTIN(__builtin_ast_param_ref, 2);
Node *__builtin_ast_param_ref(Obj *fn, const char *name) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, fn, "MakeParamRef: function");
    reflect_require(vm, name, "MakeParamRef: name");

    // Find the parameter in the function's params list
    size_t name_len = strlen(name);
    for (Obj *param = obj_fn(fn)->params; param; param = param->next) {
        if (strlen(param->name) == name_len &&
            strncmp(param->name, name, name_len) == 0) {
            param->is_used = true;
            Node *n        = alloc_node(vm, ND_VAR);
            n->var         = param;
            n->ty          = param->ty;
            return n;
        }
    }

    char msg[160];
    snprintf(msg, sizeof msg, "MakeParamRef: '%s' has no parameter '%s'",
             fn->name, name);
    reflect_link_error(vm, msg);
}

// ============================================================================
// AST Node Construction - Expressions
// ============================================================================

CC_BUILTIN(__builtin_ast_binary, 3);
Node *__builtin_ast_binary(NodeKind op, Node *left, Node *right) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, left, "MakeBinary: left operand");
    reflect_require(vm, right, "MakeBinary: right operand");

    Node *lanes = vector_operation(vm, op, left, right, left->tok);
    if (lanes)
        return lanes;
    Node *node = alloc_node(vm, op);
    node->lhs  = left;
    node->rhs  = right;
    // Type will be determined by add_type pass
    return node;
}

// The operand of ND_ADDR and the target of ND_ASSIGN must be an lvalue. What a
// macro call gives is checked when it is expanded (transform_node).
static void require_lvalue(VirtualMachine *vm, NodeKind kind, Node *n) {
    add_type(vm, n);
    const char *problem =
        cc_awaits_expansion(n) ? NULL : cc_lvalue_problem(kind, n);
    if (!problem)
        return;
    char msg[160];
    snprintf(msg, sizeof msg, "%s: %s%s",
             kind == ND_ADDR ? "MakeUnary" : "MakeAssign", problem,
             kind == ND_ADDR
                 ? "; assign it to a variable from MakeLocalVarUnique first"
                 : "");
    reflect_link_error(vm, msg);
}

CC_BUILTIN(__builtin_ast_unary, 2);
Node *__builtin_ast_unary(NodeKind op, Node *operand) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, operand, "MakeUnary: operand");

    Node *lanes = vector_operation(vm, op, operand, NULL, operand->tok);
    if (lanes)
        return lanes;
    if (op == ND_ADDR)
        require_lvalue(vm, op, operand);
    Node *node = alloc_node(vm, op);
    node->lhs  = operand;
    if (op == ND_DEREF)
        add_type(vm, node);
    return node;
}

CC_BUILTIN(__builtin_ast_cast, 2);
Node *__builtin_ast_cast(Node *expr, Type *target_type) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, expr, "MakeCast: expression");
    reflect_require(vm, target_type, "MakeCast: type");

    // A MakeMember/MakeSubscript operand has no type until add_type runs.
    add_type(vm, expr);
    Node *kept = vector_cast(vm, expr, target_type, expr->tok);
    if (kept)
        return kept;

    Node *node = alloc_node(vm, ND_CAST);
    node->lhs  = expr;
    node->ty   = target_type;
    return node;
}

// ============================================================================
// AST Node Construction - Statements
// ============================================================================

CC_BUILTIN(__builtin_ast_return, 1);
Node *__builtin_ast_return(Node *expr) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;

    Node *node = alloc_node(vm, ND_RETURN);
    node->lhs  = expr;
    return node;
}

CC_BUILTIN(__builtin_ast_block, 2);
Node *__builtin_ast_block(Node **stmts, int count) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;

    Node *node = alloc_node(vm, ND_BLOCK);

    reflect_check_no_null(vm, stmts, count, "MakeBlock: statement");
    reflect_check_unique(vm, stmts, count);
    // Link statements together
    Node  head = {};
    Node *cur  = &head;
    for (int i = 0; i < count; i++) {
        reflect_link(vm, stmts[i]);
        cur = cur->next = stmts[i];
    }
    cur->next  = NULL;
    node->body = head.next;
    return node;
}

CC_BUILTIN(__builtin_ast_block_add_stmt, 2);
Node *__builtin_ast_block_add_stmt(Node *block, Node *stmt) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, block, "BlockAddStmt: block");
    reflect_require(vm, stmt, "BlockAddStmt: statement");
    if (block->kind != ND_BLOCK)
        reflect_link_error(vm, "BlockAddStmt: block is not a block node");

    if (node_in_chain(block->body, stmt))
        reflect_link_error(vm, "statement is already in this block");
    reflect_link(vm, stmt);
    stmt->next = NULL;
    if (node_reaches(stmt, block))
        reflect_link_error(vm, "block would contain itself");
    if (!block->body) {
        block->body = stmt;
    } else {
        Node *last = block->body;
        while (last->next)
            last = last->next;
        last->next = stmt;
    }
    return block;
}

CC_BUILTIN(__builtin_ast_if, 3);
Node *__builtin_ast_if(Node *cond, Node *then_body, Node *else_body) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, cond, "MakeIf: condition");

    Node *node = alloc_node(vm, ND_IF);
    node_ctl_mut(vm, node)->cond = cond;
    node_ctl_mut(vm, node)->then = then_body;
    node_ctl_mut(vm, node)->els  = else_body;
    return node;
}

// Forward decl: defined further down (Macro Diagnostics section) but needed
// here by __builtin_ast_switch_set_default's duplicate-default check.
void __builtin_macro_error_at(Node *node, const char *fmt, ...);

CC_BUILTIN(__builtin_ast_switch, 1);
Node *__builtin_ast_switch(Node *cond) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, cond, "MakeSwitch: condition");

    Node *node         = alloc_node(vm, ND_SWITCH);
    node_ctl_mut(vm, node)->cond         = cond;
    node_ctl_mut(vm, node)->then         = alloc_node(vm, ND_BLOCK);
    return node;
}

CC_BUILTIN(__builtin_ast_switch_add_case, 3);
void __builtin_ast_switch_add_case(Node *switch_node, Node *value, Node *body) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    reflect_require(vm, switch_node, "SwitchAddCase: switch");
    reflect_require(vm, value, "SwitchAddCase: value");
    reflect_require(vm, body, "SwitchAddCase: body");
    if (switch_node->kind != ND_SWITCH)
        reflect_link_error(vm, "SwitchAddCase: node is not a switch");

    // Create a case node. cc_eval constant-folds "value" (it calls add_type
    // itself, so this works even on reflection-built nodes that were never
    // type-checked by the parser) and errors out at the macro call site if
    // it isn't a compile-time constant -- previously this took value->val
    // directly, which silently read 0 for anything but an ND_NUM literal.
    if (node_reaches(body, switch_node))
        reflect_link_error(vm, "switch would contain itself");
    Node   *case_node = alloc_node(vm, ND_CASE);
    add_type(vm, node_ctl(switch_node)->cond);
    Type *cond_ty = node_ctl(switch_node)->cond->ty;
    if (cond_ty && is_integer(cond_ty) && cond_ty->size > 8)
        reflect_link_error(vm, "SwitchAddCase: a condition wider than 64 bits "
                               "needs a quoted switch");
    long  v       = case_value(cond_ty, cc_eval(vm, value));
    node_ctl_mut(vm, case_node)->begin = v;
    node_ctl_mut(vm, case_node)->end   = v;
    case_node->lhs    = body;

    // reject a case value that collides with one already on the
    // switch, same as the parser does for hand-written switches. Must run
    // before the splice below -- once case_node is linked into case_next it
    // would trivially "collide" with itself.
    check_case_conflict(vm, cond_ty, node_ctl(switch_node)->case_next,
                        case_node);

    // Add to switch's case list
    node_ctl_mut(vm, case_node)->case_next   = node_ctl(switch_node)->case_next;
    node_ctl_mut(vm, switch_node)->case_next = case_node;
    __builtin_ast_block_add_stmt(node_ctl(switch_node)->then, case_node);
}

CC_BUILTIN(__builtin_ast_switch_set_default, 2);
void __builtin_ast_switch_set_default(Node *switch_node, Node *body) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    reflect_require(vm, switch_node, "SwitchSetDefault: switch");
    reflect_require(vm, body, "SwitchSetDefault: body");
    if (switch_node->kind != ND_SWITCH)
        reflect_link_error(vm, "SwitchSetDefault: node is not a switch");

    // a second default label silently overwrote the first with no
    // diagnostic; same fix as the parser's registration-time check.
    if (node_ctl(switch_node)->default_case)
        __builtin_macro_error_at(switch_node,
                                 "multiple default labels in one switch");

    if (node_reaches(body, switch_node))
        reflect_link_error(vm, "switch would contain itself");
    Node *def                 = alloc_node(vm, ND_CASE);
    def->lhs                  = body;
    node_ctl_mut(vm, switch_node)->default_case = def;
    __builtin_ast_block_add_stmt(node_ctl(switch_node)->then, def);
}

// ============================================================================
// AST Node Construction - Declarations
// ============================================================================

CC_BUILTIN(__builtin_ast_expr_stmt, 1);
Node *__builtin_ast_expr_stmt(Node *expr) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, expr, "MakeExprStmt: expression");

    Node *node = alloc_node(vm, ND_EXPR_STMT);
    node->lhs  = expr;
    return node;
}

// ============================================================================
// Macro Diagnostics
// ============================================================================

// The running comptime call as the user wrote it, outside any `#define`.
static Token *written_call(VirtualMachine *vm) {
    Token *tok = vm->compiler.comptime.macro_call_tok;
    while (tok->origin && !tok->from_arg)
        tok = tok->origin;
    return tok;
}

// Where to report at `tok`: for quoted code, the call that made it.
static Token *report_site(Token *tok) {
    while (tok->file && tok->file->quoted_by)
        tok = tok->file->quoted_by;
    return tok;
}

// `tok` carrying the notes MacroNoteAt left, for the report made at it.
static Token *take_notes(VirtualMachine *vm, Token *tok) {
    ExpansionFrame *notes = vm ? cc_tooling(vm)->notes : NULL;
    if (!notes)
        return tok;
    cc_tooling(vm)->notes = NULL;
    ExpansionFrame *last  = notes;
    while (last->parent)
        last = last->parent;
    last->parent = tok_rare(tok)->expansion
                       ? tok_rare(tok)->expansion
                       : vm->compiler.comptime.expansion_stack;
    Token *copy = arena_alloc(&vm->compiler.parser_arena, sizeof(Token));
    token_assign(vm, copy, tok);
    copy->next                        = NULL;
    tok_rare_mut(vm, copy)->expansion = notes;
    return copy;
}

CC_BUILTIN_VARIADIC(__builtin_macro_note_at, 2);
void __builtin_macro_note_at(Node *node, const char *fmt, ...) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !node || !node->tok)
        return;
    va_list ap;
    va_start(ap, fmt);
    char buf[4096];
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    ExpansionFrame *note =
        arena_alloc(&vm->compiler.parser_arena, sizeof(ExpansionFrame));
    memset(note, 0, sizeof *note);
    note->kind            = EXPANSION_NOTE;
    note->name            = arena_strdup(vm, buf);
    note->call_tok        = report_site(node->tok);
    ExpansionFrame **last = &cc_tooling(vm)->notes;
    while (*last)
        last = &(*last)->parent;
    *last = note;
}

CC_BUILTIN_VARIADIC(__builtin_macro_report_at, 2);
void __builtin_macro_report_at(Node *node, const char *fmt, ...) {
    VirtualMachine *vm = __builtin_current_vm;
    va_list         ap;
    va_start(ap, fmt);
    char buf[4096];
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    if (node && node->tok)
        error_tok_recover(vm, take_notes(vm, report_site(node->tok)), "%s", buf);
    else
        builtin_error(vm, "%s", buf);
}

CC_BUILTIN_VARIADIC(__builtin_macro_error_at, 2);
void __builtin_macro_error_at(Node *node, const char *fmt, ...) {
    VirtualMachine *vm = __builtin_current_vm;
    va_list         ap;
    va_start(ap, fmt);
    char buf[4096];
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    if (node && node->tok)
        error_tok(vm, take_notes(vm, report_site(node->tok)), "%s", buf);
    else
        builtin_error(vm, "%s", buf);
}

CC_BUILTIN_VARIADIC(__builtin_macro_warning_at, 2);
void __builtin_macro_warning_at(Node *node, const char *fmt, ...) {
    VirtualMachine *vm = __builtin_current_vm;
    va_list         ap;
    va_start(ap, fmt);
    char buf[4096];
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    if (!node && vm && vm->compiler.comptime.macro_call_tok) {
        warn_tok(vm, take_notes(vm, written_call(vm)), CCCC_WARN_CCCC_MACRO, "%s",
                 buf);
    } else if (node && node->tok) {
        warn_tok(vm, take_notes(vm, report_site(node->tok)), CCCC_WARN_CCCC_MACRO, "%s", buf);
    } else if (vm && (vm->compiler.warnings & CCCC_WARN_CCCC_MACRO)) {
        bool as_error =
            (vm->warnings_as_errors &&
             !(vm->compiler.warning_no_errors & CCCC_WARN_CCCC_MACRO)) ||
            (vm->compiler.warning_errors & CCCC_WARN_CCCC_MACRO);
        if (as_error)
            builtin_error(vm, "%s", buf);
        else
            cc_print_warning(vm, arena_format(vm, "warning: %s [-Wcccc-macro]\n", buf));
    }
}

CC_BUILTIN_VARIADIC(__builtin_macro_user_warning_at, 2);
void __builtin_macro_user_warning_at(Node *node, const char *fmt, ...) {
    VirtualMachine *vm = __builtin_current_vm;
    va_list         ap;
    va_start(ap, fmt);
    char buf[4096];
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    if (!node && vm && vm->compiler.comptime.macro_call_tok) {
        warn_tok(vm, take_notes(vm, written_call(vm)), CCCC_WARN_ATTRIBUTES, "%s",
                 buf);
    } else if (node && node->tok) {
        warn_tok(vm, take_notes(vm, report_site(node->tok)), CCCC_WARN_ATTRIBUTES, "%s", buf);
    } else if (vm && (vm->compiler.warnings & CCCC_WARN_ATTRIBUTES)) {
        bool as_error =
            (vm->warnings_as_errors &&
             !(vm->compiler.warning_no_errors & CCCC_WARN_ATTRIBUTES)) ||
            (vm->compiler.warning_errors & CCCC_WARN_ATTRIBUTES);
        if (as_error)
            builtin_error(vm, "%s", buf);
        else
            cc_print_warning(vm, arena_format(vm, "warning: %s\n", buf));
    }
}

// ============================================================================
// AST Node Construction - Local Variable Injection
// ============================================================================

// Allocate a local Obj and prepend it to the current function's locals list.
// Injected variables receive stack offsets later when cc_compile runs.
static Node *make_local_var_node(VirtualMachine *vm, char *name, Type *ty) {
    if (!vm || !ty)
        return NULL;

    Obj *fn = vm->compiler.current_fn;
    if (!fn) {
        // Not inside a function body — cannot inject a local
        return NULL;
    }

    Obj *var      = reflect_new_var(vm, name, strlen(name), ty);
    var->is_local = true;
    // Prepend to vm->compiler.locals, not fn->locals directly.
    // cc_expand_macros flushes vm->compiler.locals back into fn->locals at the
    // end of each function, and push_fn/pop_fn manages this for WithFn blocks.
    var->next           = vm->compiler.locals;
    vm->compiler.locals = var;

    Node *node          = alloc_node(vm, ND_VAR);
    node->var           = var;
    return node;
}

CC_BUILTIN(__builtin_ast_local_var, 2);
Node *__builtin_ast_local_var(const char *name, Type *ty) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, name, "MakeLocalVar: name");
    reflect_require(vm, ty, "MakeLocalVar: type");

    char *arena_name = arena_format(vm, "%s", name);
    return make_local_var_node(vm, arena_name, ty);
}

CC_BUILTIN(__builtin_ast_local_var_unique, 1);
Node *__builtin_ast_local_var_unique(Type *ty) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, ty, "MakeLocalVarUnique: type");

    // Use the existing gensym to produce a name that can't be captured by
    // user-written code (prefix .L.. is not valid in user identifiers)
    char *name = reflect_unique_name(vm);
    return make_local_var_node(vm, name, ty);
}

// ============================================================================
// AST Node Construction - New Expressions
// ============================================================================

CC_BUILTIN(__builtin_ast_assign, 2);
Node *__builtin_ast_assign(Node *target, Node *value) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, target, "MakeAssign: target");
    reflect_require(vm, value, "MakeAssign: value");
    require_lvalue(vm, ND_ASSIGN, target);

    Node *node = alloc_node(vm, ND_ASSIGN);
    node->lhs  = target;
    node->rhs  = value;
    // A temporary's one assignment may fill a struct with const members.
    if (target->kind == ND_VAR && target->var->name &&
        !strncmp(target->var->name, ".L..", 4)) {
        Obj *saved                    = vm->compiler.initializing_var;
        vm->compiler.initializing_var = target->var;
        add_type(vm, node);
        vm->compiler.initializing_var = saved;
    }
    return node;
}

// NULL when `name` is not a member of `obj`'s struct or union type.
static Node *member_lookup(VirtualMachine *vm, Node *obj, const char *name) {
    // Ensure lhs type is computed (mirrors struct_ref in parse.c:3796)
    add_type(vm, obj);

    Type *ty = obj->ty;
    if (!ty || (ty->kind != TY_STRUCT && ty->kind != TY_UNION))
        return NULL;

    Member *mem = (Member *)__builtin_ast_struct_member_find(ty, name);
    if (!mem) {
        // A field of an anonymous struct/union member is reached through it.
        for (Member *m = type_agg(ty)->members; m; m = m->next) {
            if (m->name || m->is_bitfield ||
                (m->ty->kind != TY_STRUCT && m->ty->kind != TY_UNION))
                continue;
            Node *through   = alloc_node(vm, ND_MEMBER);
            through->lhs    = obj;
            through->member = m;
            Node *found     = member_lookup(vm, through, name);
            if (found)
                return found;
        }
        return NULL;
    }

    Node *node   = alloc_node(vm, ND_MEMBER);
    node->lhs    = obj;
    node->member = mem;
    add_type(vm, node);
    return node;
}

CC_BUILTIN(__builtin_ast_member, 2);
Node *__builtin_ast_member(Node *obj, const char *name) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, obj, "MakeMember: object");
    reflect_require(vm, name, "MakeMember: member name");
    add_type(vm, obj);
    if (obj->ty && obj->ty->is_atomic)
        reflect_link_error(vm, "MakeMember: a member of an _Atomic struct or "
                               "union cannot be accessed");
    Node *node = member_lookup(vm, obj, name);
    if (!node)
        reflect_link_error(vm, "MakeMember: object is not a struct or union "
                               "with that member");
    return node;
}

CC_BUILTIN(__builtin_ast_funcall, 3);
Node *__builtin_ast_funcall(Node *callee, Node **args, int n) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    if (!callee)
        reflect_link_error(vm, "MakeFuncCall: callee is NULL");

    // Ensure callee's type is resolved (mirrors funcall() in parse.c:3967)
    add_type(vm, callee);

    Type *ty = callee->ty ? call_fn_type(callee) : NULL;
    if (!ty)
        reflect_link_error(vm, "MakeFuncCall: callee is not a function");

    // An argument chained WITHOUT a cast (a struct/union parameter, or none)
    // has its ->next written in place; reflect_link rejects such a node once
    // another list holds it.
    reflect_check_no_null(vm, args, n, "MakeFuncCall: argument");
    Token *tok =
        vm->compiler.comptime.macro_call_tok ? vm->compiler.comptime.macro_call_tok : callee->tok;
    CallCheck cc;
    call_check_begin(&cc, ty);
    Node  head = {};
    Node *cur  = &head;
    for (int i = 0; i < n; i++) {
        Node *arg = args[i];
        add_type(vm, arg);
        arg = call_check_arg(vm, &cc, arg, tok);
        if (!arg)
            continue;
        if (node_in_chain(head.next, arg))
            reflect_link_error(vm, "argument node appears twice in one call; "
                                   "build a separate node for each");
        reflect_link(vm, arg);
        cur = cur->next = arg;
        cur->next       = NULL;
    }
    call_check_end(vm, &cc, tok, cur);
    return call_finish(vm, callee, ty, head.next, tok, cc.deferred, false);
}

// MakeWhile/MakeFor/MakeDoWhile previously left node->brk_label/
// cont_label NULL, unlike the parser's own for/while/do handlers
// (parse_stmt.c), so a body containing break/continue had nothing to bind
// to. reflect_assign_loop_labels gives a builder loop node the same kind of
// unique label pointers new_unique_name() hands out at parse_stmt.c:516-517/
// 570-571/598-599 — SerJumpFrame matching (serialize_stmt.c) and
// parse_analysis.c's break/continue target resolution both work by pointer
// identity, so this alone is enough for the two existing consumers to treat
// a builder loop exactly like a parsed one.
static void reflect_assign_loop_labels(VirtualMachine *vm, Node *node) {
    node_ctl_mut(vm, node)->brk_label  = new_unique_name(vm);
    node_ctl_mut(vm, node)->cont_label = new_unique_name(vm);
}

// __builtin_ast_while: while(cond) body — represented as ND_FOR with init/inc
// NULL
CC_BUILTIN(__builtin_ast_while, 2);
Node *__builtin_ast_while(Node *cond, Node *body) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, cond, "MakeWhile: condition");

    Node *node = alloc_node(vm, ND_FOR);
    node_ctl_mut(vm, node)->cond = cond;
    reflect_assign_loop_labels(vm, node);
    node_ctl_mut(vm, node)->then = body;
    // node->init and node->inc left NULL — this is a while loop
    return node;
}

CC_BUILTIN(__builtin_ast_for, 4);
Node *__builtin_ast_for(Node *init, Node *cond, Node *inc, Node *body) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;

    Node *node = alloc_node(vm, ND_FOR);
    node_ctl_mut(vm, node)->init = init;
    node_ctl_mut(vm, node)->cond = cond;
    node_ctl_mut(vm, node)->inc  = inc;
    reflect_assign_loop_labels(vm, node);
    node_ctl_mut(vm, node)->then = body;
    return node;
}

CC_BUILTIN(__builtin_ast_do_while, 2);
Node *__builtin_ast_do_while(Node *body, Node *cond) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, cond, "MakeDoWhile: condition");

    Node *node = alloc_node(vm, ND_DO);
    reflect_assign_loop_labels(vm, node);
    node_ctl_mut(vm, node)->then = body;
    node_ctl_mut(vm, node)->cond = cond;
    return node;
}

// ============================================================================
// AST Node Construction - New Expression Builders
// ============================================================================

// align_to: round n up to the nearest multiple of align (mirrors parse.c)
static inline int reflect_align_to(int n, int align) {
    return (n + align - 1) / align * align;
}

// MakeCond(cond, then, else) — ternary ?: expression
CC_BUILTIN(__builtin_ast_cond, 3);
Node *__builtin_ast_cond(Node *cond, Node *then_expr, Node *else_expr) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, cond, "MakeCond: condition");
    reflect_require(vm, then_expr, "MakeCond: then expression");
    reflect_require(vm, else_expr, "MakeCond: else expression");
    Node *node = alloc_node(vm, ND_COND);
    node_ctl_mut(vm, node)->cond = cond;
    node_ctl_mut(vm, node)->then = then_expr;
    node_ctl_mut(vm, node)->els  = else_expr;
    // Type is resolved by add_type pass
    return node;
}

// MakeNull() — typed null pointer: (void *)0
CC_BUILTIN(__builtin_ast_null, 0);
Node *__builtin_ast_null(void) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    Node *zero = __builtin_ast_int_literal(0);
    if (!zero)
        return NULL;
    Node *node = alloc_node(vm, ND_CAST);
    node->lhs  = zero;
    node->ty   = pointer_to(vm, ty_void);
    return node;
}

// MakeSizeofType(ty) — sizeof(ty) as a compile-time integer literal
CC_BUILTIN(__builtin_ast_sizeof_type, 1);
Node *__builtin_ast_sizeof_type(Type *ty) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, ty, "MakeSizeofType: type");
    return __builtin_ast_int_literal(ty->size);
}

// MakeAlignofType(ty) — _Alignof(ty) as a compile-time integer literal
CC_BUILTIN(__builtin_ast_alignof_type, 1);
Node *__builtin_ast_alignof_type(Type *ty) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, ty, "MakeAlignofType: type");
    return __builtin_ast_int_literal(ty->align);
}

// MakeSizeofExpr(expr) — sizeof(expr): run add_type then return the size
CC_BUILTIN(__builtin_ast_sizeof_expr, 1);
Node *__builtin_ast_sizeof_expr(Node *expr) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, expr, "MakeSizeofExpr: expression");
    add_type(vm, expr);
    if (!expr->ty)
        reflect_link_error(vm, "MakeSizeofExpr: expression has no type");
    return __builtin_ast_int_literal(expr->ty->size);
}

// MakeSubscript(arr, idx) — arr[idx], desugared as *(arr + idx * sizeof(*arr))
// Mirrors new_add() in parse.c: the index must be pre-scaled by the element
// size so that codegen emits a plain integer ADD (it does not scale
// internally).
CC_BUILTIN(__builtin_ast_subscript, 2);
Node *__builtin_ast_subscript(Node *arr, Node *idx) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, arr, "MakeSubscript: array");
    reflect_require(vm, idx, "MakeSubscript: index");

    // Resolve types so we can inspect pointer/array base
    add_type(vm, arr);
    add_type(vm, idx);

    // Canonicalize: pointer must be on the left (handle idx + arr too)
    Node *ptr = arr;
    Node *num = idx;
    if (ptr->ty && !ptr->ty->base && num->ty && num->ty->base) {
        ptr = idx;
        num = arr;
    }

    if (ptr->ty && ptr->ty->is_vector) {
        bool  rvalue;
        Node *vec  = vector_subscript(vm, ptr, &rvalue, ptr->tok);
        Node *elem = alloc_node(vm, ND_DEREF);
        elem->lhs  = new_element_add(vm, vec, num, ptr->tok);
        add_type(vm, elem);
        return elem;
    }

    // Scale index by element size for pointer arithmetic
    if (ptr->ty && ptr->ty->base) {
        int elem_size = ptr->ty->base->size;
        // Build: num * elem_size
        Node *scale  = alloc_node(vm, ND_NUM);
        scale->val   = elem_size;
        scale->ty    = ty_long;
        Node *scaled = alloc_node(vm, ND_MUL);
        scaled->lhs  = num;
        scaled->rhs  = scale;
        scaled->ty   = num->ty ? num->ty : ty_long;
        // Build: ptr + scaled
        Node *add = alloc_node(vm, ND_ADD);
        add->lhs  = ptr;
        add->rhs  = scaled;
        add->ty   = ptr->ty; // pointer result type
        // Dereference: *(ptr + scaled)
        Node *deref = alloc_node(vm, ND_DEREF);
        deref->lhs  = add;
        return deref;
    }

    // Fallback: integer subscript (unusual but safe)
    Node *add   = alloc_node(vm, ND_ADD);
    add->lhs    = ptr;
    add->rhs    = num;
    Node *deref = alloc_node(vm, ND_DEREF);
    deref->lhs  = add;
    return deref;
}

// MakeComma(lhs, rhs) — comma expression: evaluate lhs, discard, yield rhs
CC_BUILTIN(__builtin_ast_comma, 2);
Node *__builtin_ast_comma(Node *lhs, Node *rhs) {
    return __builtin_ast_binary(ND_COMMA, lhs, rhs);
}

// ============================================================================
// AST Initializer Builders (file-scope path)
// ============================================================================

// Write a single constant scalar value to buf[0..ty->size-1].
// Calls cc_eval / cc_eval_double which error() on non-constant expressions.
static void reflect_write_constexpr(VirtualMachine *vm, char *buf, Type *ty,
                                    Node *node) {
    if (is_flonum(ty)) {
        double v = cc_eval_double(vm, node);
        if (ty->kind == TY_FLOAT)
            *(float *)buf = (float)v;
        else
            *(double *)buf = v;
        return;
    }
    int64_t v = cc_eval(vm, node);
    switch (ty->size) {
        case 1:
            *(int8_t *)buf = (int8_t)v;
            break;
        case 2:
            *(int16_t *)buf = (int16_t)v;
            break;
        case 4:
            *(int32_t *)buf = (int32_t)v;
            break;
        case 8:
            *(int64_t *)buf = v;
            break;
        default:
            error_tok(
                vm, node ? node->tok : NULL,
                "unsupported element size %d in file-scope compound literal",
                ty->size);
    }
}

// Create an anonymous static global var for a file-scope compound literal.
// Returns ND_VAR(anon_gvar); gen() will copy init_data into the data segment.
static Node *make_gvar_compound_literal(VirtualMachine *vm, Type *ty,
                                        Node **inits, int n) {
    Obj *var       = reflect_new_anon_gvar(vm, ty);
    var->is_static = true;
    // mark this reachable via the --lowered emit-event walk
    // (cc_record_emit_object, emit_events.c) the same way MakeFunction/MakeGlobalVar
    // are -- without this, --lowered never emits a definition for the anon
    // gvar this node references.
    var->is_macro_generated = true;

    char *buf               = arena_alloc(&vm->compiler.parser_arena, ty->size);
    memset(buf, 0, ty->size);
    var->init_data = buf;

    if (ty->kind == TY_ARRAY) {
        int elem_sz = ty->base->size;
        for (int i = 0; i < n && i < ty->array_len; i++) {
            reflect_write_constexpr(vm, buf + i * elem_sz, ty->base, inits[i]);
        }
    } else if (ty->kind == TY_STRUCT) {
        int i = 0;
        for (Member *m = type_agg(ty)->members; m && i < n; m = m->next) {
            if (!m->name) {
                i++;
                continue;
            }
            reflect_write_constexpr(vm, buf + m->offset, m->ty, inits[i]);
            i++;
        }
    } else if (n > 0) {
        reflect_write_constexpr(vm, buf, ty, inits[0]);
    }

    Node *node = alloc_node(vm, ND_VAR);
    node->var  = var;
    node->ty   = ty;
    return node;
}

// CompoundLiteral(ty, ...) — positional compound literal: zero + assign chain
// Mirrors parse.c:4375 compound literal lowering.
// At function scope: emits stack-var + ND_ASSIGN chain (supports non-constant
// values). At file scope: emits static anon gvar with constant init_data
//.
CC_BUILTIN(__builtin_ast_compound_literal, 3);
Node *__builtin_ast_compound_literal(Type *ty, Node **inits, int n) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, ty, "CompoundLiteral: type");
    reflect_check_no_null(vm, inits, n, "CompoundLiteral: initializer");
    Token *tok = vm->compiler.comptime.macro_call_tok;
    Obj   *fn  = vm->compiler.current_fn;
    if (!fn)
        return make_gvar_compound_literal(vm, ty, inits, n);

    char *name    = reflect_unique_name(vm);
    Obj  *var     = reflect_new_var(vm, name, strlen(name), ty);
    var->is_local = true;
    // Prepend to vm->compiler.locals (not fn->locals) so cc_expand_macros
    // picks up the new var when it flushes: fn->locals = vm->compiler.locals.
    var->next           = vm->compiler.locals;
    vm->compiler.locals = var;

    Node *zero          = alloc_node(vm, ND_MEMZERO);
    zero->var           = var;

    Node *chain         = NULL;
    reflect_check_unique(vm, inits, n);
    if (n > 0) {
        for (int i = 0; i < n; i++)
            reflect_link(vm, inits[i]);
        for (int i = 0; i < n - 1; i++)
            inits[i]->next = inits[i + 1];
        inits[n - 1]->next = NULL;
        chain              = inits[0];
    }

    Node *splice             = alloc_node(vm, ND_INIT_SPLICE);
    splice->tok              = tok;
    splice->var              = var;
    node_ctl_mut(vm, splice)->init_start_index = 0;
    Node *assignments        = node_expand_init_splice(vm, splice, chain);

    Node *init_comma         = alloc_node(vm, ND_COMMA);
    init_comma->lhs          = zero;
    init_comma->rhs          = assignments;

    Node *var_ref            = alloc_node(vm, ND_VAR);
    var_ref->var             = var;
    var_ref->ty              = ty;

    Node *result             = alloc_node(vm, ND_COMMA);
    result->lhs              = init_comma;
    result->rhs              = var_ref;
    add_type(vm, result);
    return result;
}

// InitArray(elem_ty, ...) — array compound literal with explicit element type
CC_BUILTIN(__builtin_ast_init_array, 3);
Node *__builtin_ast_init_array(Type *elem_ty, Node **elems, int n) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, elem_ty, "InitArray: element type");
    if (n <= 0 || !elems)
        reflect_link_error(vm, "InitArray: needs at least one element");
    Type *arr_ty = built_array(vm, "InitArray", elem_ty, n);
    return __builtin_ast_compound_literal(arr_ty, elems, n);
}

// InitStruct(ty, fields, values, n) — designated struct/union init
// Partial init is fine: unmentioned fields remain zero.
// At file scope: emits static anon gvar with constant init_data.
CC_BUILTIN(__builtin_ast_init_struct, 4);
Node *__builtin_ast_init_struct(Type *ty, const char **fields, Node **values,
                                int n) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, ty, "InitStruct: type");
    if (ty->kind != TY_STRUCT && ty->kind != TY_UNION)
        reflect_link_error(vm, "InitStruct: type is not a struct or union");
    if (n < 0)
        reflect_link_error(vm, "InitStruct: count is negative");
    if (n > 0) {
        reflect_require(vm, fields, "InitStruct: field names");
        reflect_require(vm, values, "InitStruct: values");
    }
    reflect_check_no_null(vm, values, n, "InitStruct: value");
    for (int i = 0; i < n; i++) {
        if (!fields[i])
            reflect_null_entry_error(vm, "InitStruct: field name", i);
        if (!__builtin_ast_struct_member_find(ty, fields[i]))
            reflect_link_error(vm, "InitStruct: no such member");
    }
    Obj *fn = vm->compiler.current_fn;
    if (!fn) {
        // File scope: static anon gvar with constant init_data
        Obj *var       = reflect_new_anon_gvar(vm, ty);
        var->is_static = true;
        // see make_gvar_compound_literal's identical comment
        // needed so the --lowered emit-event walk ever emits a definition
        // for this.
        var->is_macro_generated = true;
        char *buf = arena_alloc(&vm->compiler.parser_arena, ty->size);
        memset(buf, 0, ty->size);
        var->init_data = buf;
        for (int i = 0; i < n; i++) {
            Member *mem =
                (Member *)__builtin_ast_struct_member_find(ty, fields[i]);
            reflect_write_constexpr(vm, buf + mem->offset, mem->ty, values[i]);
        }
        Node *node = alloc_node(vm, ND_VAR);
        node->var  = var;
        node->ty   = ty;
        return node;
    }

    char *name          = reflect_unique_name(vm);
    Obj  *var           = reflect_new_var(vm, name, strlen(name), ty);
    var->is_local       = true;
    var->next           = vm->compiler.locals;
    vm->compiler.locals = var;

    Node *zero          = alloc_node(vm, ND_MEMZERO);
    zero->var           = var;

    // Emit assignments only for the specified fields; ND_MEMZERO handles the
    // rest.
    Node *assignments = alloc_node(vm, ND_NULL_EXPR);
    for (int i = 0; i < n; i++) {
        Member *mem = (Member *)__builtin_ast_struct_member_find(ty, fields[i]);

        Node *var_ref    = alloc_node(vm, ND_VAR);
        var_ref->var     = var;
        var_ref->ty      = ty;

        Node *mem_node   = alloc_node(vm, ND_MEMBER);
        mem_node->lhs    = var_ref;
        mem_node->member = mem;
        add_type(vm, mem_node);

        Node *assign = alloc_node(vm, ND_ASSIGN);
        assign->lhs  = mem_node;
        assign->rhs  = values[i];
        add_type(vm, assign);

        Node *comma = alloc_node(vm, ND_COMMA);
        comma->lhs  = assignments;
        comma->rhs  = assign;
        assignments = comma;
    }

    Node *init_comma = alloc_node(vm, ND_COMMA);
    init_comma->lhs  = zero;
    init_comma->rhs  = assignments;

    Node *var_ref    = alloc_node(vm, ND_VAR);
    var_ref->var     = var;
    var_ref->ty      = ty;

    Node *result     = alloc_node(vm, ND_COMMA);
    result->lhs      = init_comma;
    result->rhs      = var_ref;
    add_type(vm, result);
    return result;
}

// ============================================================================
// AST Type Construction - Qualified Types
// ============================================================================

// MakeConst(ty) — return a const-qualified copy of ty
CC_BUILTIN(__builtin_ast_make_const, 1);
Type *__builtin_ast_make_const(Type *ty) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, ty, "MakeConst: type");
    Type *result     = copy_type(vm, ty);
    result->is_const = true;
    return result;
}

// A copy of `ty` with the custom attribute `name`, without running its handler.
CC_BUILTIN(__builtin_ast_make_marked, 2);
Type *__builtin_ast_make_marked(Type *ty, const char *name) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, ty, "MakeMarked: type");
    reflect_require(vm, name, "MakeMarked: name");
    CustomAttrUse use = {.name = arena_strdup(vm, name), .handled = true};
    return with_custom_attrs(vm, ty, clone_custom_attr_list(vm, &use));
}

// MakeVolatile(ty) — return a volatile-qualified copy of ty
CC_BUILTIN(__builtin_ast_make_volatile, 1);
Type *__builtin_ast_make_volatile(Type *ty) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, ty, "MakeVolatile: type");
    Type *result        = copy_type(vm, ty);
    result->is_volatile = true;
    return result;
}

// ============================================================================
// Function Generation
// ============================================================================

// Helper to create a function type, optionally with a parameter list. Each
// entry in `params` must be either a fresh/owned Type (e.g. the result of
// pointer_to() or copy_type()) since they get chained via ->next here --
// never pass a shared singleton (ty_int, ty_long, ...) directly.
static Type *make_func_type_params(VirtualMachine *vm, Type *return_type,
                                   Type **params, int nparams) {
    Type *ty = arena_alloc(&vm->compiler.parser_arena, sizeof(Type));
    memset(ty, 0, sizeof(Type));
    ty->kind      = TY_FUNC;
    ty->return_ty = return_type;
    ty->size      = 8;
    ty->align     = 8;

    Type  head    = {0};
    Type *cur     = &head;
    for (int i = 0; i < nparams; i++) {
        cur->next = params[i];
        cur       = cur->next;
    }
    ty->params = head.next;
    return ty;
}

static Type *make_func_type(VirtualMachine *vm, Type *return_type) {
    return make_func_type_params(vm, return_type, NULL, 0);
}

// __builtin_ast_make_func_ptr_type: builds a pointer-to-function type, e.g.
// `T (*)(T)`, suitable for FnAddParam (the callback parameters of
// GenerateMap/reduce/filter). Each entry in param_types is copy_type()'d
// before being chained via ->next, so passing shared singletons (ty_int, a
// struct's own elem_ty, ...) here never mutates them.
CC_BUILTIN(__builtin_ast_make_func_ptr_type, 3);
Type *__builtin_ast_make_func_ptr_type(Type *return_ty, Type **param_types,
                                       int nparams) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, return_ty, "MakeFuncPtrType: return type");

    Type *copies[16];
    if (nparams > 16)
        nparams = 16;
    for (int i = 0; i < nparams; i++)
        copies[i] = copy_type(vm, param_types[i]);

    Type *fn_ty = make_func_type_params(vm, return_ty, copies, nparams);
    return pointer_to(vm, fn_ty);
}

// A reload runs a file's file-scope calls again. The Objs an earlier run
// generated (Obj.gen_site) are replaced, not collisions, and a live
// declaration is left alone: the reload pairs the new definition with it.
static bool superseded_by_reload(VirtualMachine *vm, const Obj *obj) {
    return cc_tooling(vm)->reload_file_scope_calls &&
           (obj_fn(obj)->gen_site || !obj->is_definition);
}

// Another input's generated object is not this input's to clash with: the
// linker rejects a clash between external ones, and a static is private.
static bool generated_for_other_input(VirtualMachine *vm, const Obj *obj) {
    return obj_fn(obj)->gen_site &&
           obj_fn(obj)->gen_input != vm->compiler.comptime.cur_input;
}

CC_BUILTIN(__builtin_ast_function, 2);
Obj *__builtin_ast_function(const char *name, Type *return_type) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, name, "MakeFunction: name");
    reflect_require(vm, return_type, "MakeFunction: return type");

    // Check if there's already a forward declaration for this function
    size_t name_len = strlen(name);
    Obj   *existing = NULL;

    Obj   *lists[]  = {vm->compiler.globals, vm->compiler.comptime.macro_globals};
    for (int i = 0; i < 2 && !existing; i++) {
        for (Obj *obj = lists[i]; obj; obj = obj->next) {
            if (i == 0 && superseded_by_reload(vm, obj))
                continue;
            if (i == 1 && generated_for_other_input(vm, obj))
                continue;
            if (obj->is_function && strlen(obj->name) == name_len &&
                strncmp(obj->name, name, name_len) == 0) {
                existing = obj;
                break;
            }
        }
    }

    if (existing) {
        if (existing->is_definition)
            builtin_error(vm,
                          "expected unique generated function name, got "
                          "existing definition '%s'",
                          name);

        // Update existing forward declaration to be a definition
        existing->is_definition      = true;
        existing->is_macro_generated = true;
        // Update return type if needed
        if (existing->ty && existing->ty->kind == TY_FUNC) {
            existing->ty->return_ty = return_type;
        }
        // The caller may add the parameters again.
        existing->params_restart = true;
        return existing;
    }

    // Create function type
    Type *func_type = make_func_type(vm, return_type);

    // Create the function object
    Obj *fn = arena_alloc(&vm->compiler.parser_arena, sizeof(Obj));
    memset(fn, 0, sizeof(Obj));
    fn->name               = arena_strdup(vm, name);
    fn->ty                 = func_type;
    fn->align              = 8;
    fn->is_function        = true;
    fn->is_definition      = true;
    fn->is_static          = false;
    fn->is_macro_generated = true;

    // Add to globals list. The function is not made visible to the parser
    // until source declares it, inline macro prototype synthesis declares it,
    // or __builtin_ast_publish() publishes it explicitly.
    fn->next             = vm->compiler.globals;
    vm->compiler.globals = fn;

    return fn;
}

static Node *reflect_noop_node(VirtualMachine *vm) {
    Node *noop = alloc_node(vm, ND_NULL_EXPR);
    noop->ty   = ty_void;
    return noop;
}

CC_BUILTIN(__builtin_ast_publish, 2);
Node *__builtin_ast_publish(Obj *obj, Token *tok) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, obj, "PublishNode: object");
    if (!obj->ty)
        reflect_link_error(vm, "PublishNode: object has no type");
    if (!vm->compiler.scope)
        reflect_link_error(vm, "PublishNode: no scope to publish into");

    if (tok)
        obj->tok = tok;

    int name_len = (int)strlen(obj->name);
    for (Scope *sc = vm->compiler.scope; sc; sc = sc->next) {
        for (VarScopeNode *node = sc->vars; node; node = node->next) {
            if (node->name_len != name_len ||
                strncmp(node->name, obj->name, name_len) != 0)
                continue;

            if (node->var == obj)
                return reflect_noop_node(vm);

            if (obj->is_function && node->var && node->var->is_function)
                return reflect_noop_node(vm);

            const char *fmt = "conflicting declaration for generated %s '%s'";
            const char *kind =
                obj->is_function ? "function" : "global variable";
            if (tok)
                error_tok(vm, tok, (char *)fmt, kind, obj->name);
            builtin_error(vm, fmt, kind, obj->name);
        }
    }

    VarScopeNode *decl =
        arena_alloc(&vm->compiler.parser_arena, sizeof(VarScopeNode));
    memset(decl, 0, sizeof(VarScopeNode));
    decl->name               = obj->name;
    decl->name_len           = name_len;
    decl->var                = obj;
    decl->next               = vm->compiler.scope->vars;
    vm->compiler.scope->vars = decl;
    hashmap_put2_borrowed(&vm->compiler.scope->var_map, decl->name,
                          decl->name_len, decl);
    if (cc_tooling(vm)->macro_emit_recording)
        cc_record_emit_object(vm, obj);

    return reflect_noop_node(vm);
}

CC_BUILTIN(__builtin_emit_directive, 1);
void __builtin_emit_directive(const char *line) {
    VirtualMachine *vm = __builtin_current_vm;
    cc_record_emit_source(vm, line);
}

CC_BUILTIN(__builtin_ast_publish_type, 2);
Node *__builtin_ast_publish_type(Type *ty, Token *tok) {
    VirtualMachine *vm = __builtin_current_vm;
    (void)ty;
    (void)tok;
    if (!vm)
        return NULL;
    return reflect_noop_node(vm);
}

#define CCCC_FN_CONTEXT_STACK_DEPTH 16
static Obj *_fn_context_stack[CCCC_FN_CONTEXT_STACK_DEPTH];
static Obj
    *_fn_locals_stack[CCCC_FN_CONTEXT_STACK_DEPTH]; // saved vm->compiler.locals
static int _fn_context_depth = 0;

// Where fn's locals are: inside WithFn(fn) the live list stands in for them.
static Obj **fn_locals_list(VirtualMachine *vm, Obj *fn) {
    if (vm->compiler.current_fn == fn)
        return &vm->compiler.locals;
    for (int i = _fn_context_depth - 1; i >= 0; i--)
        if (_fn_context_stack[i] == fn)
            return &_fn_locals_stack[i];
    return &obj_fn_mut(vm, fn)->locals;
}

// Puts fn's parameters in place of `old` at the end of its locals, where the
// parser has them. The two lists share their last links.
static void set_param_locals(VirtualMachine *vm, Obj *fn, Obj *old) {
    Obj **link = fn_locals_list(vm, fn);
    while (*link && *link != old)
        link = &(*link)->next;
    *link = obj_fn(fn)->params;
}

CC_BUILTIN(__builtin_ast_function_add_param, 3);
void __builtin_ast_function_add_param(Obj *fn, const char *name, Type *type) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    reflect_require(vm, fn, "FnAddParam: function");
    reflect_require(vm, name, "FnAddParam: name");
    reflect_require(vm, type, "FnAddParam: type");

    if (fn->params_restart) {
        Type *ty = arena_alloc(&vm->compiler.parser_arena, sizeof(Type));
        type_assign(vm, ty, fn->ty);
        ty->params         = NULL;
        fn->ty             = ty;
        fn->params_restart = false;
        if (obj_fn(fn)->params) {
            Obj *old                   = obj_fn(fn)->params;
            obj_fn_mut(vm, fn)->params = NULL;
            set_param_locals(vm, fn, old);
        }
    }

    // Create parameter local variable
    Obj *param = arena_alloc(&vm->compiler.parser_arena, sizeof(Obj));
    memset(param, 0, sizeof(Obj));
    param->name     = arena_strdup(vm, name);
    param->ty       = type;
    param->align    = type->align;
    param->is_local = true;
    param->is_param = true;

    // Add to function's params list (append to maintain order)
    // The first param added should be first in the list (offset -1),
    // second param should be second (offset -2), etc.
    // This matches the calling convention where arg1 is at bp[-1], arg2 at
    // bp[-2].

    // Count existing params to compute correct offset
    int param_count = 0;
    for (Obj *p = obj_fn(fn)->params; p; p = p->next)
        param_count++;
    param->offset = -(param_count + 1);
    if (obj_fn(fn)->params == NULL) {
        obj_fn_mut(vm, fn)->params = param;
        set_param_locals(vm, fn, NULL);
    } else {
        Obj *last = obj_fn(fn)->params;
        while (last->next)
            last = last->next;
        last->next = param;
    }

    // Add parameter type to function type (also append)
    Type *param_type = arena_alloc(&vm->compiler.parser_arena, sizeof(Type));
    type_assign(vm, param_type, type);
    param_type->next = NULL;
    param_type->param_name = __builtin_ast_synthetic_token(param->name);
    if (fn->ty->params == NULL) {
        fn->ty->params = param_type;
    } else {
        Type *last = fn->ty->params;
        while (last->next)
            last = last->next;
        last->next = param_type;
    }
}

static void relink_orphan_block_parents(VirtualMachine *vm, Node *node,
                                        Obj *fn);

// Without it, --emit=lowered would print the calls but not the function.
static void mark_nested_generated(VirtualMachine *vm, Obj *fn) {
    for (Obj *c = obj_fn(fn)->nested_children; c;
         c      = obj_fn(c)->next_nested_sibling) {
        c->is_macro_generated = true;
        mark_nested_generated(vm, c);
        relink_orphan_block_parents(vm, obj_fn(c)->body, c);
    }
}

// a block literal (^{... }) lifted while building fn's body outside a
// WithFn(fn) block never learns its enclosing function -- block_literal()
// (src/parse.c) sets block_fn->parent_fn from vm->compiler.current_fn at
// parse time, which is NULL here. Walk the
// finished body for ND_BLOCK_LITERAL nodes and backfill parent_fn/
// nesting_depth on any block_fn that's still unlinked, so it matches exactly
// what WithFn(fn) would have produced -- this is what lets
// belongs_to_outer_function()/calculate_chain_depth() (src/codegen.c) find a
// captured outer variable through the static chain. Mirrors the traversal
// shape of collect_node_types() (src/serialize_type.c).
static void relink_orphan_block_parents(VirtualMachine *vm, Node *node,
                                        Obj *fn) {
    if (!node)
        return;

    if (node->kind == ND_BLOCK_LITERAL && node_misc(node)->block_fn) {
        if (obj_fn(node_misc(node)->block_fn)->parent_fn == NULL) {
            obj_fn_mut(vm, node_misc(node)->block_fn)->parent_fn = fn;
            obj_fn_mut(vm, node_misc(node)->block_fn)->nesting_depth =
                obj_fn(fn)->nesting_depth + 1;
        }
        // a lifted block function is created via new_gvar and never
        // gets is_macro_generated set at parse time (block_literal() has no
        // way to know it's being parsed inside a macro-generated body --
        // that only becomes true once __builtin_ast_function_set_body
        // adopts this body onto a generated fn, here). Propagate it so the
        // block's own definition is recorded as an emit event
        // (cc_record_emit_object, emit_events.c) the same way MakeFunction/
        // PublishNode does -- otherwise --lowered silently drops the
        // lifted function's body while still emitting calls to it.
        // Recurse into the block's own body (not reached by the generic
        // node->body walk below -- that field holds the *block literal
        // expression's* children, the block function's body lives on
        // block_fn->body) so a block nested inside another generated block
        // is propagated too.
        node_misc(node)->block_fn->is_macro_generated |= fn->is_macro_generated;
        if (fn->is_macro_generated) {
            relink_orphan_block_parents(vm,
                                        obj_fn(node_misc(node)->block_fn)->body,
                                        node_misc(node)->block_fn);
            mark_nested_generated(vm, node_misc(node)->block_fn);
        }
    }

    if (node->kind == ND_SWITCH) {
        relink_orphan_block_parents(vm, node_ctl(node)->cond, fn);
        for (Node *c = node_ctl(node)->case_next; c; c = node_ctl(c)->case_next)
            relink_orphan_block_parents(vm, c->lhs, fn);
        if (node_ctl(node)->default_case)
            relink_orphan_block_parents(vm, node_ctl(node)->default_case->lhs,
                                        fn);
        relink_orphan_block_parents(vm, node->next, fn);
        return;
    }

    if (node->kind == ND_CASE) {
        relink_orphan_block_parents(vm, node->lhs, fn);
        relink_orphan_block_parents(vm, node->next, fn);
        return;
    }

    relink_orphan_block_parents(vm, node->lhs, fn);
    relink_orphan_block_parents(vm, node->rhs, fn);
    relink_orphan_block_parents(vm, node_ctl(node)->cond, fn);
    relink_orphan_block_parents(vm, node_ctl(node)->then, fn);
    relink_orphan_block_parents(vm, node_ctl(node)->els, fn);
    relink_orphan_block_parents(vm, node_atom(node)->cas_addr, fn);
    relink_orphan_block_parents(vm, node_atom(node)->cas_old, fn);
    relink_orphan_block_parents(vm, node_atom(node)->cas_new, fn);
    relink_orphan_block_parents(vm, node_ctl(node)->init, fn);
    relink_orphan_block_parents(vm, node_ctl(node)->inc, fn);
    relink_orphan_block_parents(vm, node->body, fn);
    relink_orphan_block_parents(vm, node->args, fn);

    relink_orphan_block_parents(vm, node->next, fn);
}

// Every Node pointer a walk or copy follows, in one order. Chains (body, args)
// are handled apart.
#define COPY_NODE_CTL(X)                                                       \
    X(cond) X(then) X(els) X(init) X(inc) X(static_assert_cond)
#define COPY_NODE_ATOM(X) X(cas_addr) X(cas_old) X(cas_new) X(atomic_expr)
#define COPY_NODE_MISC(X) X(va_ap) X(va_last) X(va_src)

static void node_children(Node *n, void (*visit)(void *, Node *), void *ctx) {
    visit(ctx, n->lhs);
    visit(ctx, n->rhs);
#define X(f) visit(ctx, node_ctl(n)->f);
    COPY_NODE_CTL(X)
#undef X
#define X(f) visit(ctx, node_atom(n)->f);
    COPY_NODE_ATOM(X)
#undef X
#define X(f) visit(ctx, node_misc(n)->f);
    COPY_NODE_MISC(X)
#undef X
    for (Node *c = n->body; c; c = c->next)
        visit(ctx, c);
    for (Node *c = n->args; c; c = c->next)
        visit(ctx, c);
}

// Functions given a body by the comptime run in progress.
static Obj **_set_bodies;
static int   _n_set_bodies, _cap_set_bodies;

typedef struct {
    Node  **stack;
    int     len, cap;
    HashMap seen;
    HashMap locals; // every local the tree declares or names
    Node  **blocks; // every block literal
    int     nblocks, blocks_cap;
} LocalWalk;

static void local_walk_push(void *ctx, Node *n) {
    LocalWalk *w = ctx;
    if (!n || hashmap_get_int(&w->seen, (long long)(uintptr_t)n))
        return;
    hashmap_put_int(&w->seen, (long long)(uintptr_t)n, (void *)1);
    if (w->len == w->cap) {
        w->cap   = w->cap ? w->cap * 2 : 64;
        w->stack = realloc(w->stack, (size_t)w->cap * sizeof(Node *));
    }
    w->stack[w->len++] = n;
}

static void local_walk_obj(LocalWalk *w, Obj *o) {
    if (!o || !o->is_local)
        return;
    hashmap_put_int(&w->locals, (long long)(uintptr_t)o, o);
    for (Type *t = o->ty; t; t = t->base) {
        if (t->kind == TY_VLA)
            local_walk_obj(w, type_arr(t)->vla_size);
    }
}

static void local_walk(LocalWalk *w, Node *root) {
    local_walk_push(w, root);
    while (w->len) {
        Node *n = w->stack[--w->len];
        local_walk_obj(w, n->var);
        local_walk_obj(w, node_misc(n)->ret_buffer);
        local_walk_obj(w, node_misc(n)->block_desc_var);
        local_walk_obj(w, node_atom(n)->atomic_addr);
        local_walk_obj(w, node_ctl(n)->cleanup_open);
        for (CleanupVar *cv = node_ctl(n)->cleanup_vars; cv; cv = cv->next)
            local_walk_obj(w, cv->var);
        for (int i = 0; i < node_ctl(n)->decl_var_count; i++)
            local_walk_obj(w, node_ctl(n)->decl_vars[i]);
        for (int i = 0; i < node_misc(n)->num_block_captures; i++)
            local_walk_obj(w, node_misc(n)->block_captures[i]);
        node_children(n, local_walk_push, w);
        local_walk_push(w, node_ctl(n)->init_tail);
        if (!node_misc(n)->block_fn)
            continue;
        local_walk_push(w, obj_fn(node_misc(n)->block_fn)->body);
        if (w->nblocks == w->blocks_cap) {
            w->blocks_cap = w->blocks_cap ? w->blocks_cap * 2 : 8;
            w->blocks =
                realloc(w->blocks, (size_t)w->blocks_cap * sizeof(Node *));
        }
        w->blocks[w->nblocks++] = n;
    }
}

// Moves the locals fn's body names off a list no function owns onto fn's.
// One on another function's list cannot be told from that function's own, so
// it is an error.
static void claim_locals(VirtualMachine *vm, Obj *fn, LocalWalk *w,
                         Obj **list, Obj *owner, Obj **into) {
    if (owner == fn)
        return;
    // Speed: scans the whole list for each body; many bodies quoted before any
    // is installed make this quadratic.
    Obj *stray = NULL;
    for (Obj **link = list; *link;) {
        Obj *o = *link;
        if (!hashmap_get_int(&w->locals, (long long)(uintptr_t)o)) {
            link = &o->next;
        } else if (owner) {
            stray = o; // lists are newest first: report the first declared
            link  = &o->next;
        } else {
            *link   = o->next;
            o->next = *into;
            *into   = o;
        }
    }
    if (!stray)
        return;
    builtin_error(
        vm,
        "FnSetBody: local '%s' was declared for function '%s' while building "
        "it from inside function '%s'; wrap the call in WithFn(%s) { "
        "FnSetBody(...); }",
        stray->name, fn->name, owner->name ? owner->name : "<anonymous>",
        fn->name);
}

static void adopt_body_locals(VirtualMachine *vm, Obj *fn) {
    LocalWalk w = {};
    local_walk(&w, obj_fn(fn)->body);

    Obj **into = fn_locals_list(vm, fn);
    Obj  *own  = *into;

    claim_locals(vm, fn, &w, &vm->compiler.locals, vm->compiler.current_fn,
                 &own);
    for (int i = _fn_context_depth - 1; i >= 0; i--)
        claim_locals(vm, fn, &w, &_fn_locals_stack[i], _fn_context_stack[i],
                     &own);
    *into = own;

    // One quoted outside WithFn(fn) did not know fn's parameters.
    for (int i = 0; i < w.nblocks; i++)
        cc_block_capture_locals(vm, w.blocks[i], own);

    free(w.blocks);
    free(w.stack);
    hashmap_deinit(&w.seen);
    hashmap_deinit(&w.locals);
}

CcBodyMark cc_comptime_bodies_begin(void) {
    return (CcBodyMark){_n_set_bodies, _fn_context_depth};
}

// A body can be added to after FnSetBody, so its locals are claimed again once
// the run ends. A failed run also leaves WithFn contexts open.
void cc_comptime_bodies_end(VirtualMachine *vm, CcBodyMark mark, bool ok) {
    int n             = _n_set_bodies;
    _n_set_bodies     = mark.bodies;
    _fn_context_depth = mark.depth;
    if (!ok)
        return;
    for (int i = mark.bodies; i < n; i++)
        adopt_body_locals(vm, _set_bodies[i]);
}

void cc_install_function_body(VirtualMachine *vm, Obj *fn, Node *body) {
    // If body is not already a block, wrap it
    if (body->kind != ND_BLOCK) {
        Node *block = alloc_node(vm, ND_BLOCK);
        block->body = body;
        obj_fn_mut(vm, fn)->body    = block;
    } else {
        obj_fn_mut(vm, fn)->body = body;
    }

    // CRITICAL: Run add_type on the body to assign types to all nodes
    // This is necessary for code generation to work correctly
    add_type(vm, obj_fn(fn)->body);

    // bind free `goto label` / `&&label` references produced by a
    // Quote() template against labels this body defines.
    cc_resolve_body_label_refs(vm, fn);
}

CC_BUILTIN(__builtin_ast_function_set_body, 2);
void __builtin_ast_function_set_body(Obj *fn, Node *body) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    reflect_require(vm, fn, "FnSetBody: function");
    reflect_require(vm, body, "FnSetBody: body");

    cc_install_function_body(vm, fn, body);

    adopt_body_locals(vm, fn);
    if (_n_set_bodies == _cap_set_bodies) {
        _cap_set_bodies = _cap_set_bodies ? _cap_set_bodies * 2 : 8;
        _set_bodies     = realloc(_set_bodies,
                                  (size_t)_cap_set_bodies * sizeof(Obj *));
    }
    _set_bodies[_n_set_bodies++] = fn;

    // A block literal lifted while parsing the body learns its enclosing
    // function, and that it is generated, only here.
    relink_orphan_block_parents(vm, obj_fn(fn)->body, fn);

    if (fn->is_macro_generated)
        mark_nested_generated(vm, fn);

    // Mark as having a definition
    fn->is_definition = true;
}

CC_BUILTIN(__builtin_ast_function_set_static, 2);
void __builtin_ast_function_set_static(Obj *fn, bool is_static) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    reflect_require(vm, fn, "FnSetStatic: function");
    fn->is_static = is_static;
}

CC_BUILTIN(__builtin_ast_function_set_inline, 2);
void __builtin_ast_function_set_inline(Obj *fn, bool is_inline) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    reflect_require(vm, fn, "FnSetInline: function");
    fn->is_inline = is_inline;
}

CC_BUILTIN(__builtin_ast_function_set_variadic, 2);
void __builtin_ast_function_set_variadic(Obj *fn, bool is_variadic) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    reflect_require(vm, fn, "FnSetVariadic: function");
    if (fn->ty)
        fn->ty->is_variadic = is_variadic;
}

// FnPrototype(name, ret) — create a forward declaration (no body).
// The same params API (FnAddParam) applies; use
// PublishNode to make it visible in scope.
CC_BUILTIN(__builtin_ast_function_prototype, 2);
Obj *__builtin_ast_function_prototype(const char *name, Type *return_type) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, name, "FnPrototype: name");
    reflect_require(vm, return_type, "FnPrototype: return type");

    size_t name_len = strlen(name);

    // If a forward-declaration or prototype already exists, return it.
    Obj *lists[] = {vm->compiler.globals, vm->compiler.comptime.macro_globals};
    for (int i = 0; i < 2; i++) {
        for (Obj *obj = lists[i]; obj; obj = obj->next) {
            if (i == 1 && generated_for_other_input(vm, obj))
                continue;
            if (obj->is_function && strlen(obj->name) == name_len &&
                strncmp(obj->name, name, name_len) == 0) {
                return obj;
            }
        }
    }

    Type *func_type = make_func_type(vm, return_type);

    Obj  *fn        = arena_alloc(&vm->compiler.parser_arena, sizeof(Obj));
    memset(fn, 0, sizeof(Obj));
    fn->name               = arena_strdup(vm, name);
    fn->ty                 = func_type;
    fn->align              = 8;
    fn->is_function        = true;
    fn->is_definition      = false; // prototype, no body
    fn->is_static          = false;
    fn->is_macro_generated = true;

    fn->next               = vm->compiler.globals;
    vm->compiler.globals   = fn;
    return fn;
}

// ============================================================================
// Programmatic Attribute Application — AddAttribute
// ============================================================================

// Apply an attribute string to an AST-generated function.
// Delegates to cc_apply_attr_to_fn in parse.c which handles mode attrs,
// standard C23/GNU attrs, and custom @attrs uniformly.
CC_BUILTIN(__builtin_ast_add_attribute, 2);
void __builtin_ast_add_attribute(Obj *fn, const char *attr_text) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    reflect_require(vm, fn, "AddAttribute: function");
    reflect_require(vm, attr_text, "AddAttribute: attribute text");
    cc_apply_attr_to_fn(vm, fn, attr_text, vm->compiler.comptime.macro_call_tok);
}

// ============================================================================
// Global Variable Generation
// ============================================================================

// Create a new named global variable.  The type determines layout; use
// __builtin_ast_make_array(char_ty, len) to get a char[len] type so that
// the codegen init_data copy (codegen.c) copies the right number of bytes.
CC_BUILTIN(__builtin_ast_global_var, 2);
Obj *__builtin_ast_global_var(const char *name, Type *ty) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, name, "GlobalVar: name");
    reflect_require(vm, ty, "GlobalVar: type");

    size_t name_len = strlen(name);

    // An earlier call of this input already drained its globals.
    for (Obj *obj = vm->compiler.comptime.macro_globals; obj; obj = obj->next) {
        if (!obj->is_function && obj->is_definition &&
            !generated_for_other_input(vm, obj) && !strcmp(obj->name, name))
            builtin_error(vm, "expected unique generated global name, got existing "
                  "definition '%s'",
                  name);
    }

    // Reuse an existing forward declaration if present (same logic as
    // __builtin_ast_function).
    for (Obj *obj = vm->compiler.globals; obj; obj = obj->next) {
        if (superseded_by_reload(vm, obj))
            continue;
        if (!obj->is_function && strlen(obj->name) == name_len &&
            strncmp(obj->name, name, name_len) == 0) {
            if (obj->is_definition)
                builtin_error(vm, "expected unique generated global name, got existing "
                      "definition '%s'",
                      name);
            obj->is_definition      = true;
            obj->is_macro_generated = true;
            obj->ty                 = ty;
            obj->align              = ty->align;
            if (cc_tooling(vm)->macro_emit_recording)
                cc_record_emit_object(vm, obj);
            return obj;
        }
    }

    Obj *var = arena_alloc(&vm->compiler.parser_arena, sizeof(Obj));
    memset(var, 0, sizeof(Obj));
    var->name          = arena_strdup(vm, name);
    var->ty            = ty;
    var->align         = ty->align;
    var->is_function   = false;
    var->is_definition = true;
    var->is_static =
        false; // default: external linkage; call _set_static to change
    var->is_macro_generated = true;

    var->next               = vm->compiler.globals;
    vm->compiler.globals    = var;
    if (cc_tooling(vm)->macro_emit_recording)
        cc_record_emit_object(vm, var);
    return var;
}

// Set the initial data for a global variable.  data[0..len-1] is copied into
// the arena.  The variable's type must have ty->size == len; use
// MakeArray(char_ty, len) to ensure the sizes match.
CC_BUILTIN(__builtin_ast_global_var_set_init_data, 3);
void __builtin_ast_global_var_set_init_data(Obj *var, const char *data,
                                            int len) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    reflect_require(vm, var, "GlobalVarSetInitData: variable");
    reflect_require(vm, data, "GlobalVarSetInitData: data");
    if (len <= 0)
        reflect_link_error(vm, "GlobalVarSetInitData: length is not positive");
    char *buf = arena_alloc(&vm->compiler.parser_arena, len);
    memcpy(buf, data, len);
    var->init_data = buf;
}

// Set the static flag on a generated global (true = internal linkage).
CC_BUILTIN(__builtin_ast_global_var_set_static, 2);
void __builtin_ast_global_var_set_static(Obj *var, bool is_static) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    reflect_require(vm, var, "GlobalVarSetStatic: variable");
    var->is_static = is_static;
}

// ============================================================================
// Function-building context: WithFn support
// ============================================================================

// Push a new function context: saves current_fn and vm->compiler.locals, then
// switches both to fn.  Any vars allocated inside the WithFn block (e.g. from
// CompoundLiteral) go into fn->locals via vm->compiler.locals; they are flushed
// back to fn->locals on pop so assign_stack_offsets sees them correctly.
CC_BUILTIN(__builtin_ast_push_fn, 1);
void __builtin_ast_push_fn(Obj *fn) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    reflect_require(vm, fn, "WithFn: function");
    if (_fn_context_depth >= CCCC_FN_CONTEXT_STACK_DEPTH) {
        builtin_error(vm, "__builtin_ast_push_fn: function context stack overflow (max %d)",
              CCCC_FN_CONTEXT_STACK_DEPTH);
        return;
    }
    int d                   = _fn_context_depth++;
    _fn_context_stack[d]    = vm->compiler.current_fn;
    _fn_locals_stack[d]     = vm->compiler.locals; // save outer locals pointer
    vm->compiler.current_fn = fn;
    vm->compiler.locals     = obj_fn(fn)->locals; // switch to inner fn's locals
}

// Pop the most recently pushed function context.  Flushes any vars that were
// added to vm->compiler.locals during the WithFn block into fn->locals, then
// restores the outer current_fn and locals.
CC_BUILTIN(__builtin_ast_pop_fn, 0);
void __builtin_ast_pop_fn(void) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    if (_fn_context_depth <= 0) {
        // Unmatched pop — reset to NULL rather than crashing.
        vm->compiler.current_fn = NULL;
        return;
    }
    // Flush vars added inside the block back into the inner function.
    if (vm->compiler.current_fn)
        obj_fn_mut(vm, vm->compiler.current_fn)->locals = vm->compiler.locals;
    // a WithFn(fn) {... Quote(...)... } body attached by any means
    // gets its free template label references bound here, before the inner
    // function context is popped.
    if (vm->compiler.current_fn && obj_fn(vm->compiler.current_fn)->body)
        cc_resolve_body_label_refs(vm, vm->compiler.current_fn);
    int d                   = --_fn_context_depth;
    vm->compiler.current_fn = _fn_context_stack[d];
    vm->compiler.locals     = _fn_locals_stack[d]; // restore outer locals
}

// ============================================================================
// WithLoop(loop) / LoopSetBody(loop, body) — scoped loop-body context
// ============================================================================
//
// MakeWhile/MakeFor/MakeDoWhile assign a loop node's brk_label/cont_label at
// construction time (reflect_assign_loop_labels, above). But C evaluates
// function-call arguments before the call, so a Quote("{ break; }") passed
// directly as the `body` argument is parsed before
// MakeWhile/MakeFor/MakeDoWhile ever runs -- no fix inside those three
// builders can change that. WithLoop(loop) {
// LoopSetBody(loop, Quote(...)); } instead builds the (bodyless) loop node
// first, then parses the eager Quote() *inside* a block that has already
// installed the loop's labels, exactly mirroring WithFn(fn) { ... Quote(...)
// ... } for functions above.

#define CCCC_LOOP_CONTEXT_STACK_DEPTH 16
static Node *_loop_context_stack[CCCC_LOOP_CONTEXT_STACK_DEPTH];
static char *_loop_brk_stack[CCCC_LOOP_CONTEXT_STACK_DEPTH];
static char *_loop_cont_stack[CCCC_LOOP_CONTEXT_STACK_DEPTH];
static int   _loop_context_depth = 0;

// Push a loop context: saves brk_label/cont_label, then installs loop's own
// labels, as parse_stmt.c does around a real loop body.
CC_BUILTIN(__builtin_ast_push_loop, 1);
void __builtin_ast_push_loop(Node *loop) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    reflect_require(vm, loop, "WithLoop: loop");
    if (_loop_context_depth >= CCCC_LOOP_CONTEXT_STACK_DEPTH) {
        builtin_error(vm, "__builtin_ast_push_loop: loop context stack overflow (max %d)",
              CCCC_LOOP_CONTEXT_STACK_DEPTH);
        return;
    }
    int d                             = _loop_context_depth++;
    _loop_context_stack[d]            = loop;
    _loop_brk_stack[d]                = vm->compiler.brk_label;
    _loop_cont_stack[d]               = vm->compiler.cont_label;
    vm->compiler.brk_label            = node_ctl(loop)->brk_label;
    vm->compiler.cont_label           = node_ctl(loop)->cont_label;
}

// Pop the most recently pushed loop context, restoring the outer brk_label/
// cont_label.
CC_BUILTIN(__builtin_ast_pop_loop, 0);
void __builtin_ast_pop_loop(void) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    if (_loop_context_depth <= 0) {
        // Unmatched pop — reset to NULL rather than crashing (matches
        // __builtin_ast_pop_fn's own fallback).
        vm->compiler.brk_label  = NULL;
        vm->compiler.cont_label = NULL;
        return;
    }
    int d                           = --_loop_context_depth;
    vm->compiler.brk_label          = _loop_brk_stack[d];
    vm->compiler.cont_label         = _loop_cont_stack[d];
}

// Attach body to loop — used either standalone (body already built
// elsewhere) or, typically, inside a WithLoop(loop) block so a Quote() call
// constructing body parses against loop's own brk_label/cont_label.
CC_BUILTIN(__builtin_ast_loop_set_body, 2);
Node *__builtin_ast_loop_set_body(Node *loop, Node *body) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !loop || !body)
        return loop;

    if (node_reaches(body, loop))
        reflect_link_error(vm, "loop would contain itself");
    node_ctl_mut(vm, loop)->then = body;
    return loop;
}

// ============================================================================
// FP-style array generators (GenerateSum/map/reduce/filter)
// ============================================================================

// __builtin_generate_sum(elem_ty): publishes
//   T sum_T(T *arr, size_t n) { T total = 0; for (...) total += arr[i]; return
//   total; }
// True when a macro-generated definition named `name` already exists, so a
// generator can publish once per element type and ignore repeat calls.
static bool generated_fn_defined(VirtualMachine *vm, const char *name) {
    Obj *lists[] = {vm->compiler.globals, vm->compiler.comptime.macro_globals};
    for (int i = 0; i < 2; i++)
        for (Obj *obj = lists[i]; obj; obj = obj->next)
            if (obj->is_function && obj->is_definition &&
                obj->is_macro_generated && !strcmp(obj->name, name) &&
                !(i == 0 && superseded_by_reload(vm, obj)))
                return true;
    return false;
}

CC_BUILTIN(__builtin_generate_sum, 1);
void __builtin_generate_sum(Type *elem_ty) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !elem_ty)
        return;

    char gname[128];
    strcpy(gname, "sum_");
    strcat(gname, __builtin_ast_type_c_name(elem_ty));
    if (generated_fn_defined(vm, gname))
        return;

    Type *size_ty = __builtin_ast_get_type("size_t");
    Obj  *fn      = __builtin_ast_function(gname, elem_ty);
    __builtin_ast_function_add_param(fn, "arr",
                                     __builtin_ast_make_pointer(elem_ty));
    __builtin_ast_function_add_param(fn, "n", size_ty);

    __builtin_ast_push_fn(fn);

    Node *total = __builtin_ast_local_var("total", elem_ty);
    Node *i     = __builtin_ast_local_var("i", size_ty);

    Node *block = __builtin_ast_block(NULL, 0);
    __builtin_ast_block_add_stmt(
        block, __builtin_ast_expr_stmt(
                   __builtin_ast_assign(total, __builtin_ast_int_literal(0))));

    Node *init = __builtin_ast_expr_stmt(
        __builtin_ast_assign(i, __builtin_ast_int_literal(0)));
    Node *cond =
        __builtin_ast_binary(ND_LT, i, __builtin_ast_param_ref(fn, "n"));
    Node *inc = __builtin_ast_assign(
        i, __builtin_ast_binary(ND_ADD, i, __builtin_ast_int_literal(1)));
    Node *body = __builtin_ast_expr_stmt(__builtin_ast_assign(
        total,
        __builtin_ast_binary(
            ND_ADD, total,
            __builtin_ast_subscript(__builtin_ast_param_ref(fn, "arr"), i))));

    __builtin_ast_block_add_stmt(block,
                                 __builtin_ast_for(init, cond, inc, body));
    __builtin_ast_block_add_stmt(block, __builtin_ast_return(total));

    __builtin_ast_function_set_body(fn, block);
    __builtin_ast_pop_fn();

    __builtin_ast_publish(fn, 0);
}

// __builtin_generate_map(elem_ty): publishes
//   void map_T(T *arr, size_t n, T *out, T (*f)(T)) { for (...) out[i] =
//   f(arr[i]); }
CC_BUILTIN(__builtin_generate_map, 1);
void __builtin_generate_map(Type *elem_ty) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !elem_ty)
        return;

    char gname[128];
    strcpy(gname, "map_");
    strcat(gname, __builtin_ast_type_c_name(elem_ty));
    if (generated_fn_defined(vm, gname))
        return;

    Type *size_ty = __builtin_ast_get_type("size_t");
    Type *cb_ty =
        __builtin_ast_make_func_ptr_type(elem_ty, (Type *[]){elem_ty}, 1);

    Obj *fn = __builtin_ast_function(gname, __builtin_ast_get_type("void"));
    __builtin_ast_function_add_param(fn, "arr",
                                     __builtin_ast_make_pointer(elem_ty));
    __builtin_ast_function_add_param(fn, "n", size_ty);
    __builtin_ast_function_add_param(fn, "out",
                                     __builtin_ast_make_pointer(elem_ty));
    __builtin_ast_function_add_param(fn, "f", cb_ty);

    __builtin_ast_push_fn(fn);

    Node *i     = __builtin_ast_local_var("i", size_ty);

    Node *block = __builtin_ast_block(NULL, 0);
    Node *init  = __builtin_ast_expr_stmt(
        __builtin_ast_assign(i, __builtin_ast_int_literal(0)));
    Node *cond =
        __builtin_ast_binary(ND_LT, i, __builtin_ast_param_ref(fn, "n"));
    Node *inc = __builtin_ast_assign(
        i, __builtin_ast_binary(ND_ADD, i, __builtin_ast_int_literal(1)));

    Node *call =
        __builtin_ast_funcall(__builtin_ast_param_ref(fn, "f"),
                              (Node *[]){__builtin_ast_subscript(
                                  __builtin_ast_param_ref(fn, "arr"), i)},
                              1);
    Node *body = __builtin_ast_expr_stmt(__builtin_ast_assign(
        __builtin_ast_subscript(__builtin_ast_param_ref(fn, "out"), i), call));

    __builtin_ast_block_add_stmt(block,
                                 __builtin_ast_for(init, cond, inc, body));

    __builtin_ast_function_set_body(fn, block);
    __builtin_ast_pop_fn();

    __builtin_ast_publish(fn, 0);
}

// __builtin_generate_reduce(elem_ty): publishes
//   T reduce_T(T *arr, size_t n, T init, T (*f)(T, T)) {
//       T acc = init; for (...) acc = f(acc, arr[i]); return acc;
//   }
CC_BUILTIN(__builtin_generate_reduce, 1);
void __builtin_generate_reduce(Type *elem_ty) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !elem_ty)
        return;

    char gname[128];
    strcpy(gname, "reduce_");
    strcat(gname, __builtin_ast_type_c_name(elem_ty));
    if (generated_fn_defined(vm, gname))
        return;

    Type *size_ty = __builtin_ast_get_type("size_t");
    Type *cb_ty   = __builtin_ast_make_func_ptr_type(
        elem_ty, (Type *[]){elem_ty, elem_ty}, 2);

    Obj *fn = __builtin_ast_function(gname, elem_ty);
    __builtin_ast_function_add_param(fn, "arr",
                                     __builtin_ast_make_pointer(elem_ty));
    __builtin_ast_function_add_param(fn, "n", size_ty);
    __builtin_ast_function_add_param(fn, "init", elem_ty);
    __builtin_ast_function_add_param(fn, "f", cb_ty);

    __builtin_ast_push_fn(fn);

    Node *acc   = __builtin_ast_local_var("acc", elem_ty);
    Node *i     = __builtin_ast_local_var("i", size_ty);

    Node *block = __builtin_ast_block(NULL, 0);
    __builtin_ast_block_add_stmt(
        block, __builtin_ast_expr_stmt(__builtin_ast_assign(
                   acc, __builtin_ast_param_ref(fn, "init"))));

    Node *init_stmt = __builtin_ast_expr_stmt(
        __builtin_ast_assign(i, __builtin_ast_int_literal(0)));
    Node *cond =
        __builtin_ast_binary(ND_LT, i, __builtin_ast_param_ref(fn, "n"));
    Node *inc = __builtin_ast_assign(
        i, __builtin_ast_binary(ND_ADD, i, __builtin_ast_int_literal(1)));

    Node *call = __builtin_ast_funcall(
        __builtin_ast_param_ref(fn, "f"),
        (Node *[]){acc, __builtin_ast_subscript(
                            __builtin_ast_param_ref(fn, "arr"), i)},
        2);
    Node *body = __builtin_ast_expr_stmt(__builtin_ast_assign(acc, call));

    __builtin_ast_block_add_stmt(block,
                                 __builtin_ast_for(init_stmt, cond, inc, body));
    __builtin_ast_block_add_stmt(block, __builtin_ast_return(acc));

    __builtin_ast_function_set_body(fn, block);
    __builtin_ast_pop_fn();

    __builtin_ast_publish(fn, 0);
}

// __builtin_generate_filter(elem_ty): publishes
//   void filter_T(T *arr, size_t n, T *out, size_t *out_n, bool (*pred)(T)) {
//       size_t count = 0;
//       for (...) if (pred(arr[i])) out[count] = arr[i], count += 1;
//       *out_n = count;
//   }
CC_BUILTIN(__builtin_generate_filter, 1);
void __builtin_generate_filter(Type *elem_ty) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !elem_ty)
        return;

    char gname[128];
    strcpy(gname, "filter_");
    strcat(gname, __builtin_ast_type_c_name(elem_ty));
    if (generated_fn_defined(vm, gname))
        return;

    Type *size_ty = __builtin_ast_get_type("size_t");
    Type *cb_ty   = __builtin_ast_make_func_ptr_type(
        __builtin_ast_get_type("_Bool"), (Type *[]){elem_ty}, 1);

    Obj *fn = __builtin_ast_function(gname, __builtin_ast_get_type("void"));
    __builtin_ast_function_add_param(fn, "arr",
                                     __builtin_ast_make_pointer(elem_ty));
    __builtin_ast_function_add_param(fn, "n", size_ty);
    __builtin_ast_function_add_param(fn, "out",
                                     __builtin_ast_make_pointer(elem_ty));
    __builtin_ast_function_add_param(fn, "out_n",
                                     __builtin_ast_make_pointer(size_ty));
    __builtin_ast_function_add_param(fn, "pred", cb_ty);

    __builtin_ast_push_fn(fn);

    Node *i     = __builtin_ast_local_var("i", size_ty);
    Node *count = __builtin_ast_local_var("count", size_ty);

    Node *block = __builtin_ast_block(NULL, 0);
    __builtin_ast_block_add_stmt(
        block, __builtin_ast_expr_stmt(
                   __builtin_ast_assign(count, __builtin_ast_int_literal(0))));

    Node *init = __builtin_ast_expr_stmt(
        __builtin_ast_assign(i, __builtin_ast_int_literal(0)));
    Node *cond =
        __builtin_ast_binary(ND_LT, i, __builtin_ast_param_ref(fn, "n"));
    Node *inc = __builtin_ast_assign(
        i, __builtin_ast_binary(ND_ADD, i, __builtin_ast_int_literal(1)));

    Node *elem = __builtin_ast_subscript(__builtin_ast_param_ref(fn, "arr"), i);
    Node *pred_call = __builtin_ast_funcall(__builtin_ast_param_ref(fn, "pred"),
                                            (Node *[]){elem}, 1);

    Node *then_block = __builtin_ast_block(NULL, 0);
    __builtin_ast_block_add_stmt(
        then_block,
        __builtin_ast_expr_stmt(__builtin_ast_assign(
            __builtin_ast_subscript(__builtin_ast_param_ref(fn, "out"), count),
            elem)));
    __builtin_ast_block_add_stmt(
        then_block,
        __builtin_ast_expr_stmt(__builtin_ast_assign(
            count, __builtin_ast_binary(ND_ADD, count,
                                        __builtin_ast_int_literal(1)))));

    Node *body = __builtin_ast_if(pred_call, then_block, NULL);

    __builtin_ast_block_add_stmt(block,
                                 __builtin_ast_for(init, cond, inc, body));
    __builtin_ast_block_add_stmt(
        block,
        __builtin_ast_expr_stmt(__builtin_ast_assign(
            __builtin_ast_unary(ND_DEREF, __builtin_ast_param_ref(fn, "out_n")),
            count)));

    __builtin_ast_function_set_body(fn, block);
    __builtin_ast_pop_fn();

    __builtin_ast_publish(fn, 0);
}

// ============================================================================
// AST Dump Functions
// ============================================================================

// ---------------------------------------------------------------------------
// dumpTree: reuse the existing cc_dump_node text renderer
// ---------------------------------------------------------------------------

CC_BUILTIN(__builtin_dump_tree, 1);
void __builtin_dump_tree(Node *node) {
    VirtualMachine *vm = __builtin_current_vm;
    (void)vm;
    if (!node)
        return;
    cc_dump_node(stdout, node, /*verbose=*/0);
    fflush(stdout);
}

CC_BUILTIN_CSTR(__builtin_dump_tree_to_string, 1);
const char *__builtin_dump_tree_to_string(Node *node) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !node)
        return NULL;

    char  *buf  = NULL;
    size_t size = 0;
    FILE  *f    = open_memstream(&buf, &size);
    if (!f)
        return NULL;
    cc_dump_node(f, node, /*verbose=*/0);
    fclose(f);

    // Copy into arena so the caller owns a stable pointer
    char *result = arena_alloc(&vm->compiler.parser_arena, size + 1);
    memcpy(result, buf, size);
    result[size] = '\0';
    free(buf);
    return result;
}

// ---------------------------------------------------------------------------
// dumpAstGen: emit the Make*() builder calls that reconstruct the node
// ---------------------------------------------------------------------------

// Forward declaration (mutually recursive with emit_ast_gen_list)
static void emit_ast_gen(FILE *f, Node *node);

static void emit_ast_gen_list(FILE *f, Node *node) {
    if (!node) {
        fprintf(f, "NULL, 0");
        return;
    }
    // Parenthesised so the commas stay in one Make*() macro argument.
    int n = 0;
    fprintf(f, "((Node*[]){");
    for (Node *p = node; p; p = p->next, n++) {
        if (n)
            fprintf(f, ", ");
        emit_ast_gen(f, p);
    }
    fprintf(f, "}), %d", n);
}

// MakeFuncCall() casts each argument to its parameter type itself, so that
// cast is left out of the printed argument.
static void emit_ast_gen_args(FILE *f, Node *args, Type *param) {
    if (!args) {
        fprintf(f, "NULL, 0");
        return;
    }
    int n = 0;
    fprintf(f, "((Node*[]){");
    for (Node *p = args; p; p = p->next, n++) {
        if (n)
            fprintf(f, ", ");
        bool implicit =
            param && p->kind == ND_CAST && is_compatible(p->ty, param);
        emit_ast_gen(f, implicit ? p->lhs : p);
        param = param ? param->next : NULL;
    }
    fprintf(f, "}), %d", n);
}

static void emit_c_string(FILE *f, const char *s) {
    fputc('"', f);
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\')
            fprintf(f, "\\%c", c);
        else if (c < 32 || c >= 127)
            fprintf(f, "\\%03o", c);
        else
            fputc(c, f);
    }
    fputc('"', f);
}

// Arrays, function types and anonymous tags have no GetType() spelling.
static bool type_is_spellable(Type *ty) {
    while (ty && ty->kind == TY_PTR)
        ty = ty->base;
    return ty && ty->kind != TY_ARRAY && ty->kind != TY_VLA &&
           ty->kind != TY_FUNC && __builtin_ast_type_name(ty);
}

static void emit_type_gen(FILE *f, Type *ty) {
    if (ty->is_const)
        fprintf(f, "MakeConst(");
    if (ty->is_volatile)
        fprintf(f, "MakeVolatile(");
    if (ty->kind == TY_PTR) {
        fprintf(f, "MakePointer(");
        emit_type_gen(f, ty->base);
        fprintf(f, ")");
    } else {
        fprintf(f, "GetType(");
        emit_c_string(f, __builtin_ast_type_name(ty));
        fprintf(f, ")");
    }
    if (ty->is_volatile)
        fprintf(f, ")");
    if (ty->is_const)
        fprintf(f, ")");
}

static void emit_call(FILE *f, const char *name, Node **operands, int n) {
    fprintf(f, "%s(", name);
    for (int i = 0; i < n; i++) {
        if (i)
            fprintf(f, ", ");
        emit_ast_gen(f, operands[i]);
    }
    fprintf(f, ")");
}

#define EMIT_CALL(name, ...)                                                   \
    emit_call(f, name, (Node *[]){__VA_ARGS__},                                \
              sizeof((Node *[]){__VA_ARGS__}) / sizeof(Node *))

static void emit_ast_gen(FILE *f, Node *node) {
    if (!node) {
        fprintf(f, "NULL");
        return;
    }

    switch (node->kind) {
        case ND_NUM:
            if (node->ty &&
                (node->ty->kind == TY_FLOAT || node->ty->kind == TY_DOUBLE ||
                 node->ty->kind == TY_LDOUBLE))
                fprintf(f, "MakeFloatLiteral(%.17Lg)", node_lit(node)->fval);
            else
                fprintf(f, "MakeIntLiteral(%lld)", (long long)node->val);
            break;
        case ND_VAR:
            if (node->var && node->var->is_string_literal) {
                fprintf(f, "MakeStringLiteral(");
                emit_c_string(f, (const char *)node->var->init_data);
                fprintf(f, ")");
            } else if (node->var && node->var->name) {
                fprintf(f, "MakeVarRef(\"%s\")", node->var->name);
            } else {
                fprintf(f, "/* VAR(?) */");
            }
            break;
        case ND_ASSIGN:
            EMIT_CALL("MakeAssign", node->lhs, node->rhs);
            break;
        case ND_MEMBER:
            fprintf(f, "MakeMember(");
            emit_ast_gen(f, node->lhs);
            if (node->member && node->member->name)
                fprintf(f, ", \"%.*s\")", node->member->name->len,
                        node->member->name->loc);
            else
                fprintf(f, ", \"?\")");
            break;
        case ND_FUNCALL:
            fprintf(f, "MakeFuncCall(");
            emit_ast_gen(f, node->lhs);
            fprintf(f, ", ");
            emit_ast_gen_args(f, node->args,
                              node->func_ty ? node->func_ty->params : NULL);
            fprintf(f, ")");
            break;
        case ND_FOR:
            if (!node_ctl(node)->init && !node_ctl(node)->inc)
                EMIT_CALL("MakeWhile", node_ctl(node)->cond,
                          node_ctl(node)->then);
            else
                EMIT_CALL("MakeFor", node_ctl(node)->init, node_ctl(node)->cond,
                          node_ctl(node)->inc, node_ctl(node)->then);
            break;
        case ND_DO:
            EMIT_CALL("MakeDoWhile", node_ctl(node)->then,
                      node_ctl(node)->cond);
            break;
        case ND_RETURN:
            EMIT_CALL("MakeReturn", node->lhs);
            break;
        case ND_IF:
            EMIT_CALL("MakeIf", node_ctl(node)->cond, node_ctl(node)->then,
                      node_ctl(node)->els);
            break;
        case ND_BLOCK:
            fprintf(f, "MakeBlock(");
            emit_ast_gen_list(f, node->body);
            fprintf(f, ")");
            break;
        case ND_EXPR_STMT:
            EMIT_CALL("MakeExprStmt", node->lhs);
            break;
        case ND_VECTOR_OP:
            if (node->val >= VECTOR_SHUFFLE) {
                fprintf(f, "/* %s */", cc_node_kind_name(node->kind));
                break;
            }
            if (node->val != ND_CAST) {
                const char *name = cc_node_kind_name((NodeKind)node->val);
                fprintf(f, node->rhs ? "MakeBinary(NK_%s, " : "MakeUnary(NK_%s, ",
                        name);
                emit_ast_gen(f, node->lhs);
                if (node->rhs) {
                    fprintf(f, ", ");
                    emit_ast_gen(f, node->rhs);
                }
                fprintf(f, ")");
                break;
            }
            __attribute__((fallthrough));
        case ND_CAST:
            fprintf(f, "MakeCast(");
            emit_ast_gen(f, node->lhs);
            fprintf(f, ", ");
            if (type_is_spellable(node->ty))
                emit_type_gen(f, node->ty);
            else
                fprintf(f, "/* unspellable type */ NULL");
            fprintf(f, ")");
            break;
        default:
            if (node->lhs && node->rhs) {
                fprintf(f, "MakeBinary(NK_%s, ",
                        cc_node_kind_name(node->kind));
                emit_ast_gen(f, node->lhs);
                fprintf(f, ", ");
                emit_ast_gen(f, node->rhs);
                fprintf(f, ")");
            } else if (node->lhs) {
                fprintf(f, "MakeUnary(NK_%s, ", cc_node_kind_name(node->kind));
                emit_ast_gen(f, node->lhs);
                fprintf(f, ")");
            } else {
                fprintf(f, "/* %s */", cc_node_kind_name(node->kind));
            }
            break;
    }
}

#undef EMIT_CALL

CC_BUILTIN(__builtin_dump_ast_gen, 1);
void __builtin_dump_ast_gen(Node *node) {
    VirtualMachine *vm = __builtin_current_vm;
    (void)vm;
    if (!node)
        return;
    emit_ast_gen(stdout, node);
    fprintf(stdout, "\n");
    fflush(stdout);
}

CC_BUILTIN_CSTR(__builtin_dump_ast_gen_to_string, 1);
const char *__builtin_dump_ast_gen_to_string(Node *node) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !node)
        return NULL;

    char  *buf  = NULL;
    size_t size = 0;
    FILE  *f    = open_memstream(&buf, &size);
    if (!f)
        return NULL;
    emit_ast_gen(f, node);
    fclose(f);

    char *result = arena_alloc(&vm->compiler.parser_arena, size + 1);
    memcpy(result, buf, size);
    result[size] = '\0';
    free(buf);
    return result;
}

// ============================================================================
// Quasi-quoting: __builtin_quote / __builtin_quote_n (ticket #1)
// ============================================================================

// Classify a token as a splice point:
//   returns  N>0 if the token is $N (positional, index N)
//   returns -1   if the token is $$ (incremental sugar)
//   returns  0   if not a splice point
static int quote_splice_kind(Token *tok) {
    if (tok->kind != TK_IDENT || tok->len < 2 || tok->loc[0] != '$')
        return 0;
    // "$$" — incremental sugar
    if (tok->len == 2 && tok->loc[1] == '$')
        return -1;
    // "$N..." — all remaining chars must be decimal digits
    for (int i = 1; i < tok->len; i++)
        if (tok->loc[i] < '0' || tok->loc[i] > '9')
            return 0;
    char buf[32];
    int  numlen = tok->len - 1;
    if (numlen > 20)
        return 0; // absurdly large index: not a splice point
    memcpy(buf, tok->loc + 1, numlen);
    buf[numlen] = '\0';
    int n       = atoi(buf);
    return n > 0 ? n : 0;
}

// Scan the token stream:
//   - detects mixing of $N/$@N positional and $$/$@ incremental (error on mix)
//   - rewrites the k-th $$ or $@ to a canonical $k or $@k token
//     (collapsing the multi-token $@N / $@ sequences in-place)
//   - sets *splice_mask (bit k-1) for each $@k splice index seen
//   - returns the maximum index referenced (0 if no splice points)
//   - returns -1 on mixing error
static int quote_scan_and_rewrite(VirtualMachine *vm, Token *toks,
                                  uint64_t *splice_mask) {
    bool has_positional  = false;
    bool has_incremental = false;
    int  max_index       = 0;
    int  incr_counter    = 0;
    if (splice_mask)
        *splice_mask = 0;

    for (Token *t = toks; t && t->kind != TK_EOF; t = t->next) {
        // Check for $@ splice syntax: a lone '$' ident followed by '@' punct.
        // $@N  → positional splice (index N)
        // $@   → incremental splice (next sequential index)
        if (t->kind == TK_IDENT && t->len == 1 && t->loc[0] == '$' && t->next &&
            t->next->kind == TK_PUNCT && t->next->len == 1 &&
            t->next->loc[0] == '@') {
            Token *at_tok  = t->next;
            Token *num_tok = at_tok->next;
            int    k;

            if (num_tok && num_tok->kind == TK_NUM) {
                // $@N positional splice
                has_positional = true;
                if (has_incremental) {
                    error_tok(vm, t,
                              "__builtin_quote: cannot mix positional ($@N) "
                              "and incremental "
                              "($@ / $$) splice syntax in one template");
                    return -1;
                }
                // Parse the index from the number token's text
                int  numlen = (num_tok->len < 20) ? num_tok->len : 20;
                char buf[32];
                memcpy(buf, num_tok->loc, numlen);
                buf[numlen] = '\0';
                k           = atoi(buf);
                if (k <= 0) {
                    error_tok(
                        vm, t,
                        "__builtin_quote: $@0 is not a valid splice index "
                        "(splice indices start at 1)");
                    return -1;
                }
                // Collapse three tokens ($ @ N) into one token.
                // Keep t->loc pointing into the template file buffer so that
                // error diagnostics can compute the correct column offset.
                // Since "$@N" is literally in the template text, spanning
                // t->loc through the end of num_tok covers the exact text.
                t->len  = (int)(num_tok->loc + num_tok->len - t->loc);
                t->next = num_tok->next; // skip @ and N tokens
            } else {
                // $@ incremental splice
                has_incremental = true;
                if (has_positional) {
                    error_tok(vm, t,
                              "__builtin_quote: cannot mix positional ($@N) "
                              "and incremental "
                              "($@ / $$) splice syntax in one template");
                    return -1;
                }
                incr_counter++;
                k = incr_counter;
                // Collapse two tokens ($ @) into one named $@k
                char *newname = arena_format(vm, "$@%d", k);
                t->loc        = newname;
                t->len        = (int)strlen(newname);
                t->next       = at_tok->next; // skip @ token
            }

            if (k > max_index)
                max_index = k;
            if (splice_mask && k >= 1 && k <= 64)
                *splice_mask |= (uint64_t)1 << (k - 1);
            continue;
        }

        // Regular $N / $$ scalar splice points
        int k = quote_splice_kind(t);
        if (k == 0)
            continue;

        if (k == -1) {
            // $$ incremental
            has_incremental = true;
            if (has_positional) {
                error_tok(vm, t,
                          "__builtin_quote: cannot mix $N positional and $$ "
                          "incremental "
                          "splice syntax in one template");
                return -1;
            }
            incr_counter++;
            // Rewrite this token's loc/len to "$<incr_counter>"
            char *newname = arena_format(vm, "$%d", incr_counter);
            t->loc        = newname;
            t->len        = (int)strlen(newname);
            if (incr_counter > max_index)
                max_index = incr_counter;
        } else {
            // $N positional
            has_positional = true;
            if (has_incremental) {
                error_tok(vm, t,
                          "__builtin_quote: cannot mix $N positional and $$ "
                          "incremental "
                          "splice syntax in one template");
                return -1;
            }
            if (k > max_index)
                max_index = k;
        }
    }
    return max_index;
}

// Push a placeholder variable with the given name into a Scope's var list
// (arena-allocated).  Typed from the corresponding argument node if
// available, else ty_long.
static Obj *quote_push_placeholder(VirtualMachine *vm, Scope *sc, char *name,
                                   Node *arg_node) {
    int name_len = (int)strlen(name);

    // Derive type from the argument node if available.
    Type *ty = ty_long; // safe fallback
    if (arg_node) {
        add_type(vm, arg_node);
        if (arg_node->ty)
            ty = arg_node->ty;
    }

    Obj *var = arena_alloc(&vm->compiler.parser_arena, sizeof(Obj));
    memset(var, 0, sizeof(Obj));
    var->name  = name;
    var->ty    = ty;
    var->align = ty->align;
    // a $k/$@k quote placeholder behaves like a local pseudo-variable
    // (scoped to this one quote_core call, never a real global with
    // data-segment storage) -- mark it is_local so guard in
    // primary() (src/parse.c), which now also applies while Quote() forces
    // in_macro_mode true for its own reentrant parse, doesn't mistake it
    // for a non-local global that needs to be part of vm->compiler.globals.
    var->is_local = true;

    VarScopeNode *snode =
        arena_alloc(&vm->compiler.parser_arena, sizeof(VarScopeNode));
    memset(snode, 0, sizeof(VarScopeNode));
    snode->var      = var;
    if (arg_node && !node_is_stmt_kind(arg_node))
        snode->quoted = arg_node;
    snode->name     = name;
    snode->name_len = name_len;
    snode->next     = sc->vars;
    sc->vars        = snode;

    // Also register in the hashmap so find_var can locate the placeholder
    // even after push_scope initializes sc->var_map (which happens when the
    // compound literal creates its anonymous variable via new_var).
    hashmap_put2_borrowed(&sc->var_map, name, name_len, snode);

    return var;
}

// Substitution walk state
typedef struct {
    VirtualMachine
          *vm; // compiler context (needed for ND_INIT_SPLICE expansion)
    Obj   *placeholder_vars[64]; // placeholder_vars[i] = Obj for $(i+1)
    Obj   *splice_vars[64];      // splice_vars[i]      = Obj for $@(i+1)
    Node **arg_nodes;
    int    n_args;
    bool   stmt_used[64]; // a statement-kind $k already substituted once
    Node  *root;          // the template's root node
    HashMap placed;       // use of an argument -> the node that takes its place
} QuoteSubstState;

static long long copy_key(const void *p) {
    return (long long)(uintptr_t)p;
}

static Node *copy_node_for_reuse(VirtualMachine *vm, Node *n, bool in_block);

// A use of `$k` in the finished template. The first one in any template holds
// the argument's own nodes; later ones copy what cannot appear twice.
static Node *quote_place_arg(QuoteSubstState *s, Node *use) {
    Node *arg                               = node_misc(use)->quoted_arg;
    node_misc_mut(s->vm, use)->quoted_arg   = NULL;
    Node *placed = arg->is_quote_placed ? copy_node_for_reuse(s->vm, use, false)
                                        : use;
    arg->is_quote_placed = true;
    hashmap_put_int(&s->placed, copy_key(use), placed);
    hashmap_put_int(&s->placed, copy_key(placed), placed);
    return placed;
}

// The argument index of `node` when it names a scalar placeholder, else -1.
static int quote_placeholder_index(const QuoteSubstState *s,
                                   const Node            *node) {
    if (!node || node->kind != ND_VAR || !node->var)
        return -1;
    for (int i = 0; i < s->n_args && i < 64; i++)
        if (s->placeholder_vars[i] && node->var == s->placeholder_vars[i])
            return i;
    return -1;
}

// A statement placed twice is re-linked through ->next.
static Node *quote_take_stmt(QuoteSubstState *s, int i) {
    if (s->stmt_used[i])
        reflect_link_error(s->vm, "quote placeholder repeated in one list; "
                                  "build a separate node for each use");
    s->stmt_used[i] = true;
    return s->arg_nodes[i];
}

// If stmt is an ND_EXPR_STMT whose sole expression is a reference to a splice
// placeholder $@k, return the caller's node chain for index k.  Otherwise NULL.
static Node *splice_chain_for(QuoteSubstState *s, Node *stmt);

// Like splice_chain_for but for a bare expression-position arg (ND_VAR
// directly, not wrapped in ND_EXPR_STMT).  Returns true and sets *out_chain if
// arg is a
// $@k placeholder; false otherwise.  *out_chain may be NULL for an empty
// splice.
static bool splice_chain_for_arg(QuoteSubstState *s, Node *arg,
                                 Node **out_chain) {
    if (!arg || arg->kind != ND_VAR || !arg->var)
        return false;
    for (int i = 0; i < s->n_args && i < 64; i++) {
        if (s->splice_vars[i] && arg->var == s->splice_vars[i]) {
            *out_chain = s->arg_nodes[i];
            return true;
        }
    }
    return false;
}

static Node *splice_chain_for(QuoteSubstState *s, Node *stmt) {
    if (!stmt || stmt->kind != ND_EXPR_STMT)
        return NULL;
    Node *inner = stmt->lhs;
    if (!inner || inner->kind != ND_VAR || !inner->var)
        return NULL;
    for (int i = 0; i < s->n_args && i < 64; i++) {
        if (s->splice_vars[i] && inner->var == s->splice_vars[i])
            return s->arg_nodes[i]; // chain head (may be NULL = empty splice)
    }
    return NULL;                    // not a splice placeholder
}

// A node placed twice in one statement or argument list would loop through
// ->next. `list` is the list built so far, always NUL-terminated by the caller.
static void quote_check_unlinked(QuoteSubstState *s, const Node *list,
                                 const Node *added, bool whole_chain) {
    for (const Node *x = added; x; x = whole_chain ? x->next : NULL)
        if (node_in_chain(list, x))
            reflect_link_error(s->vm, "quote placeholder repeated in one "
                                      "list; build a separate node for each "
                                      "use");
}

// Walk the parsed tree and replace ND_VAR placeholder nodes with arg nodes.
// Mirrors the transform_node() field traversal in pragma.c.
// Splice placeholders ($@k) are expanded in statement-list positions (body).
// Using $@k outside a statement-list position is a compile-time error.
static Node *quote_substitute(QuoteSubstState *s, Node *node) {
    if (!node)
        return NULL;

    if (node_misc(node)->quoted_arg)
        return quote_place_arg(s, node);
    Node *placed = hashmap_get_int(&s->placed, copy_key(node));
    if (placed)
        return placed;

    // `$k;` with a statement argument: the statement replaces the whole
    // expression statement.
    if (node->kind == ND_EXPR_STMT) {
        int i = quote_placeholder_index(s, node->lhs);
        if (i >= 0 && node_is_stmt_kind(s->arg_nodes[i])) {
            // The splice rewrites ->next, which would drop the siblings. A
            // node a builder already linked is reflect_link's error.
            if (s->arg_nodes[i]->next &&
                s->arg_nodes[i]->list_link != LINK_LINKED)
                error_tok(s->vm, node->tok,
                          "__builtin_quote: $%d has statements after it; "
                          "splice the list with `$@%d;`, or one statement "
                          "with CopyNode",
                          i + 1, i + 1);
            Node *stmt = quote_take_stmt(s, i);
            reflect_link(s->vm, stmt);
            return stmt;
        }
    }

    // If this is a var reference to one of our placeholders, substitute it
    if (node->kind == ND_VAR && node->var) {
        // Scalar placeholder $k → 1:1 replacement
        int k = quote_placeholder_index(s, node);
        if (k >= 0) {
            if (node != s->root)
                error_tok(s->vm, node->tok,
                          "__builtin_quote: $%d is a statement; use it as "
                          "one (`$%d;`)",
                          k + 1, k + 1);
            return quote_take_stmt(s, k);
        }
        // Splice placeholder $@k used as a sub-expression → error.
        // (Direct arg-list and initializer positions are handled elsewhere.)
        for (int i = 0; i < s->n_args && i < 64; i++) {
            if (s->splice_vars[i] && node->var == s->splice_vars[i]) {
                error_tok(
                    s->vm, node->tok,
                    "__builtin_quote: $@%d is only valid in statement-list "
                    "position (inside a block { }), as a direct call "
                    "argument, or as the sole element of a compound-literal "
                    "initializer; cannot be used as a sub-expression",
                    i + 1);
                return node; // return unchanged to avoid a NULL crash
            }
        }
    }

    // Initializer-list splice: expand deferred compound-literal $@k splice
    if (node->kind == ND_INIT_SPLICE) {
        if (!node->lhs || node->lhs->kind != ND_VAR || !node->lhs->var)
            error("ND_INIT_SPLICE: missing splice var (internal error)");
        for (int i = 0; i < s->n_args && i < 64; i++) {
            if (s->splice_vars[i] && node->lhs->var == s->splice_vars[i]) {
                Node *chain = s->arg_nodes[i];
                return node_expand_init_splice(s->vm, node, chain);
            }
        }
        error("ND_INIT_SPLICE: unresolved splice var (internal error)");
        return node;
    }

    // Recurse into all child fields (same set as transform_node in pragma.c)
    node->lhs  = quote_substitute(s, node->lhs);
    node->rhs  = quote_substitute(s, node->rhs);
    node_ctl_mut(s->vm, node)->cond = quote_substitute(s, node_ctl(node)->cond);
    node_ctl_mut(s->vm, node)->then = quote_substitute(s, node_ctl(node)->then);
    node_ctl_mut(s->vm, node)->els  = quote_substitute(s, node_ctl(node)->els);
    node_ctl_mut(s->vm, node)->init = quote_substitute(s, node_ctl(node)->init);
    if (node->kind == ND_CAS) {
        NodeAtom *a = node_atom_mut(s->vm, node);
        a->cas_addr = quote_substitute(s, a->cas_addr);
        a->cas_old  = quote_substitute(s, a->cas_old);
        a->cas_new  = quote_substitute(s, a->cas_new);
    }
    node_ctl_mut(s->vm, node)->inc  = quote_substitute(s, node_ctl(node)->inc);
    // va_ap/va_last/va_src are the parsed __builtin_va_* annotation
    // trees (Node.va_form, ast.h) -- independently-parsed subtrees, not
    // aliases into node's own lhs/rhs/etc, so they need the same
    // placeholder substitution as any other child field or a quoted
    // variadic function body would keep a stale $k placeholder in its
    // serializer annotation after substitution.
    node_misc_mut(s->vm, node)->va_ap =
        quote_substitute(s, node_misc(node)->va_ap);
    node_misc_mut(s->vm, node)->va_last =
        quote_substitute(s, node_misc(node)->va_last);
    node_misc_mut(s->vm, node)->va_src =
        quote_substitute(s, node_misc(node)->va_src);

    if (node->kind == ND_BLOCK_LITERAL && node_misc(node)->block_fn) {
        ObjFn *fn = obj_fn_mut(s->vm, node_misc(node)->block_fn);
        fn->body  = quote_substitute(s, fn->body);
    }

    // body is a statement chain linked via ->next.
    // Splice placeholders in body position expand to N statements.
    if (node->body) {
        Node  head_val = {};
        Node *cur      = &head_val;
        for (Node *st = node->body; st;) {
            Node *next_st = st->next;
            st->next      = NULL; // isolate before recursing

            Node *chain   = splice_chain_for(s, st);
            if (chain) {
                // Append the entire caller-provided chain
                quote_check_unlinked(s, head_val.next, chain, true);
                cc_claim_spliced_chain(s->vm, chain);
                Node *tail = chain;
                while (tail->next)
                    tail = tail->next;
                cur->next = chain;
                cur       = tail;
            } else {
                Node *sub = quote_substitute(s, st);
                if (sub) {
                    quote_check_unlinked(s, head_val.next, sub, false);
                    cur->next = sub;
                    cur       = sub;
                    cur->next = NULL;
                }
            }
            st = next_st;
        }
        cur->next  = NULL;
        node->body = head_val.next;
    }

    // args is an argument chain linked via ->next.
    // Splice placeholders ($@k) in direct arg position expand to N expressions.
    if (node->args) {
        bool has_splice = false;
        for (Node *a = node->args; a; a = a->next) {
            Node *dummy;
            if (splice_chain_for_arg(s, a, &dummy)) {
                has_splice = true;
                break;
            }
        }

        if (has_splice) {
            Node  head_val = {};
            Node *cur      = &head_val;
            for (Node *a = node->args; a;) {
                Node *next_a = a->next;
                a->next      = NULL;

                Node *chain;
                if (splice_chain_for_arg(s, a, &chain)) {
                    if (chain) {
                        quote_check_unlinked(s, head_val.next, chain, true);
                        cc_claim_spliced_chain(s->vm, chain);
                        Node *tail = chain;
                        while (tail->next)
                            tail = tail->next;
                        cur->next = chain;
                        cur       = tail;
                    }
                    // Empty splice: arg disappears (chain == NULL → no-op)
                } else {
                    Node *sub = quote_substitute(s, a);
                    if (sub) {
                        quote_check_unlinked(s, head_val.next, sub, false);
                        reflect_link(s->vm, sub);
                        cur->next = sub;
                        cur       = sub;
                        cur->next = NULL;
                    }
                }
                cur->next = NULL;
                a         = next_a;
            }
            node->args = head_val.next;
        } else {
            for (Node **a = &node->args; *a; a = &(*a)->next) {
                Node *next = (*a)->next;
                *a         = quote_substitute(s, *a);
                (*a)->next = next;
            }
        }
    }

    // switch case chains
    for (Node *c = node_ctl(node)->case_next; c; c = node_ctl(c)->case_next)
        c->lhs = quote_substitute(s, c->lhs);
    if (node_ctl(node)->default_case)
        node_ctl(node)->default_case->lhs =
            quote_substitute(s, node_ctl(node)->default_case->lhs);

    return node;
}

static void quote_rebind_macro_scope(VirtualMachine *vm, Node *node,
                                     Scope *old_scope, Scope *new_scope) {
    if (!node || node_misc(node)->quoted_arg)
        return;

    if (node->kind == ND_MACRO_CALL &&
        node_misc(node)->macro_scope == old_scope)
        node_misc_mut(vm, node)->macro_scope = new_scope;

    quote_rebind_macro_scope(vm, node->lhs, old_scope, new_scope);
    quote_rebind_macro_scope(vm, node->rhs, old_scope, new_scope);
    quote_rebind_macro_scope(vm, node_ctl(node)->cond, old_scope, new_scope);
    quote_rebind_macro_scope(vm, node_ctl(node)->then, old_scope, new_scope);
    quote_rebind_macro_scope(vm, node_ctl(node)->els, old_scope, new_scope);
    quote_rebind_macro_scope(vm, node_atom(node)->cas_addr, old_scope, new_scope);
    quote_rebind_macro_scope(vm, node_atom(node)->cas_old, old_scope, new_scope);
    quote_rebind_macro_scope(vm, node_atom(node)->cas_new, old_scope, new_scope);
    quote_rebind_macro_scope(vm, node_ctl(node)->init, old_scope, new_scope);
    quote_rebind_macro_scope(vm, node_ctl(node)->inc, old_scope, new_scope);

    for (Node *st = node->body; st; st = st->next)
        quote_rebind_macro_scope(vm, st, old_scope, new_scope);

    for (Node *a = node->args; a; a = a->next)
        quote_rebind_macro_scope(vm, a, old_scope, new_scope);

    for (Node *c = node_ctl(node)->case_next; c; c = node_ctl(c)->case_next)
        quote_rebind_macro_scope(vm, c->lhs, old_scope, new_scope);
    if (node_ctl(node)->default_case)
        quote_rebind_macro_scope(vm, node_ctl(node)->default_case->lhs,
                                 old_scope, new_scope);
}

// Determine lexically whether an unbraced template holds more than one
// top-level statement: a ';' at bracket/paren/brace depth 0 that is not the
// last non-EOF token. Depth tracking keeps a `for (a; b; c)` header (and an
// already-braced template, which never sees depth return to 0 mid-stream)
// from being misdetected as multi-statement.
static bool quote_is_multi_stmt(Token *tok) {
    int depth = 0;
    for (Token *t = tok; t && t->kind != TK_EOF; t = t->next) {
        if (t->kind != TK_PUNCT)
            continue;
        if (equal(t, "(") || equal(t, "[") || equal(t, "{"))
            depth++;
        else if (equal(t, ")") || equal(t, "]") || equal(t, "}"))
            depth--;
        else if (depth == 0 && t->len == 1 && t->loc[0] == ';') {
            if (t->next && t->next->kind != TK_EOF)
                return true;
        }
    }
    return false;
}

// Determine lexically whether the token stream should be parsed as a statement.
// Uses the first token kind/text and, as a fallback, whether the last
// non-EOF token is ';' (expression-statement form).
static bool quote_is_stmt(Token *tok) {
    if (!tok || tok->kind == TK_EOF)
        return false;

    // Compound statement starting with '{'
    if (tok->kind == TK_PUNCT && equal(tok, "{"))
        return true;

    // Statement-initiating keywords
    if (tok->kind == TK_KEYWORD) {
        static const char *stmt_kws[] = {
            "return", "if",       "while", "for",  "do",      "switch",
            "break",  "continue", "goto",  "case", "default", NULL};
        for (int i = 0; stmt_kws[i]; i++)
            if (equal(tok, (char *)stmt_kws[i]))
                return true;
    }

    // An `asm(...)` statement: `asm` is a keyword, but the GNU-spelled
    // `__asm__` / `__asm` aliases stmt() also accepts (parse_stmt.c) are
    // plain identifiers -- match all three by text regardless of kind.
    if (equal(tok, "asm") || equal(tok, "__asm__") || equal(tok, "__asm"))
        return true;

    // If the last non-EOF token is ';' it is an expression-statement
    for (Token *t = tok; t && t->kind != TK_EOF; t = t->next)
        if (!t->next || t->next->kind == TK_EOF)
            if (t->kind == TK_PUNCT && t->len == 1 && t->loc[0] == ';')
                return true;

    return false;
}

// After quote_substitute, walk the AST and re-apply parameter casts + arity
// validation for any ND_FUNCALL nodes that had $@k splice placeholders (which
// bypassed parse-time checking in funcall()).
static void recheck_spliced_funcalls(VirtualMachine *vm, Node *node) {
    if (!node)
        return;
    recheck_spliced_funcalls(vm, node->lhs);
    recheck_spliced_funcalls(vm, node->rhs);
    recheck_spliced_funcalls(vm, node_ctl(node)->cond);
    recheck_spliced_funcalls(vm, node_ctl(node)->then);
    recheck_spliced_funcalls(vm, node_ctl(node)->els);
    recheck_spliced_funcalls(vm, node_atom(node)->cas_addr);
    recheck_spliced_funcalls(vm, node_atom(node)->cas_old);
    recheck_spliced_funcalls(vm, node_atom(node)->cas_new);
    recheck_spliced_funcalls(vm, node_ctl(node)->init);
    recheck_spliced_funcalls(vm, node_ctl(node)->inc);
    for (Node *n = node->body; n; n = n->next)
        recheck_spliced_funcalls(vm, n);
    for (Node *a = node->args; a; a = a->next)
        recheck_spliced_funcalls(vm, a);

    if (node->kind != ND_FUNCALL || !node->has_splice_arg)
        return;
    node->has_splice_arg = false;

    CallCheck cc;
    call_check_begin(&cc, node->func_ty);
    Node  head = {};
    Node *cur  = &head;
    for (Node *a = node->args, *next; a; a = next) {
        next     = a->next;
        a->next  = NULL;
        Node *ck = call_check_arg(vm, &cc, a, node->tok);
        if (ck)
            cur = cur->next = ck;
    }
    call_check_end(vm, &cc, node->tok, cur);
    node->args = head.next;
    cc_validate_call(vm, node);
}

// Shared implementation for both public entry points.
static Node *quote_core(VirtualMachine *vm, const char *tmpl, Node **nodes,
                        int n) {
    if (!vm || !tmpl)
        return NULL;

    // 1. Tokenize the template string
    Token *toks = tokenize_string(vm, "<quote>", tmpl);
    if (!toks)
        return NULL;
    convert_pp_tokens(vm, toks);
    cc_reject_pragma_operators(vm, toks);

    // 1b.: a template with more than one top-level statement used to
    // silently drop everything after the first one unless the caller wrapped
    // it in braces (Quote() parsed exactly one statement, via cc_parse_stmt,
    // and never inspected the leftover tokens). Detect that shape and
    // re-tokenize the brace-wrapped source so Quote("a; b;") means exactly
    // what Quote("{ a; b; }") already means -- one ND_BLOCK holding every
    // statement. Re-tokenizing (rather than splicing synthetic '{'/'}'
    // tokens onto the existing chain) keeps $N rewriting and the parse below
    // each running exactly once, over the final chain only.
    if (quote_is_multi_stmt(toks)) {
        char *braced = arena_format(vm, "{ %s }", tmpl);
        toks         = tokenize_string(vm, "<quote>", braced);
        if (!toks)
            return NULL;
        convert_pp_tokens(vm, toks);
    }
    if (vm->compiler.comptime.macro_call_tok)
        toks->file->quoted_by = written_call(vm);

    // 2. Scan, validate mixing, rewrite $$ / $@ / $@N
    uint64_t splice_mask = 0;
    int      max_index   = quote_scan_and_rewrite(vm, toks, &splice_mask);
    if (max_index < 0)
        return NULL; // mixing error already reported

    // 3. Validate count (the array form enforces this; variadic derives n)
    if (max_index > n) {
        error_tok(vm, toks,
                  "__builtin_quote: template references $%d but only %d "
                  "argument%s supplied",
                  max_index, n, n == 1 ? "" : "s");
        return NULL;
    }

    // 4. Build the placeholder scope. Not on the stack: a syntax error in the
    //    template longjmps past this frame and leaves it on the chain.
    enter_scope(vm);
    Scope *quote_scope  = vm->compiler.scope;
    Scope *older_scopes = vm->compiler.all_scopes;

    QuoteSubstState subst;
    memset(&subst, 0, sizeof(subst));
    subst.vm        = vm;
    Obj *saved_quote_fn       = cc_tooling(vm)->quote_fn;
    cc_tooling(vm)->quote_fn  = vm->compiler.current_fn;
    subst.arg_nodes = nodes;
    subst.n_args    = (n < 64) ? n : 64;

    // Register scalar placeholders $k for all referenced indices
    for (int k = 1; k <= max_index; k++) {
        Node *arg  = (k - 1 < n) ? nodes[k - 1] : NULL;
        char *name = arena_format(vm, "$%d", k);
        Obj  *var  = quote_push_placeholder(vm, quote_scope, name, arg);
        subst.placeholder_vars[k - 1] = var;
    }

    // Register splice placeholders $@k for each $@k / $@ index seen
    for (int k = 1; k <= max_index && k <= 64; k++) {
        if (!(splice_mask & ((uint64_t)1 << (k - 1))))
            continue;
        char *name = arena_format(vm, "$@%d", k);
        // Type doesn't matter for splice placeholders — the whole
        // ND_EXPR_STMT wrapper is discarded during substitution.
        Obj *var = quote_push_placeholder(vm, quote_scope, name, NULL);
        var->is_splice_placeholder = true;
        subst.splice_vars[k - 1]   = var;
    }

    // 5. Parse (auto-detect expr vs stmt)
    //
    // Quote/QuoteN are called from comptime *execution* (a
    // comptime function's body calling Quote(...) as it runs), which for a
    // file-scope-called macro like this one happens after
    // compile_macro_program already reset in_macro_mode to false -- same
    // situation as GetType()/VarRef()/FindGlobal() in this file. Set
    // comptime_splice_active for the duration so a name referenced only
    // inside the quoted template (e.g. an FFI builtin declared but never
    // otherwise mentioned in the comptime program's own source) can still
    // trigger is_typename()/find_tag()/primary()'s demand-driven splice
    // hooks in src/parse.c. Deliberately NOT in_macro_mode itself: that
    // flag also gates primary()'s macro-vs-ordinary-call dispatch, and a
    // Quote()d call to a *sibling comptime function* (e.g.
    // Quote("other_comptime_fn()")) needs that dispatch to keep behaving
    // as if in_macro_mode were still false here, exactly as it already did
    // before this call -- forcing in_macro_mode itself was tried first and
    // broke exactly that case (a comptime-to-comptime call written inside a
    // quoted template).
    bool saved_splice_active            = vm->compiler.comptime.comptime_splice_active;
    vm->compiler.comptime.comptime_splice_active = true;

    // Template labels/gotos are hygienic: they must be resolved against each
    // other here, not leak onto whichever function's goto/label worklists
    // happen to be live. Snapshot the list heads so the entries this parse
    // prepends form a well-defined range [head, saved_*). During a post-parse
    // macro-expansion pass the live cleanup chain is stale arena state from
    // whichever function parsed last, so zero it for the template parse.
    Node             *saved_gotos       = vm->compiler.gotos;
    Node             *saved_labels      = vm->compiler.labels;
    CleanupChainNode *saved_clean_chain = vm->compiler.cur_cleanup_chain;
    if (cc_tooling(vm)->in_macro_expansion)
        vm->compiler.cur_cleanup_chain = NULL;

    Token *rest           = NULL;
    Node  *result         = NULL;
    bool   parsed_as_stmt = quote_is_stmt(toks);
    if (parsed_as_stmt) {
        result = cc_parse_stmt(vm, &rest, toks);
    } else {
        result = cc_parse_expr(vm, &rest, toks);
    }
    cc_tooling(vm)->quote_fn                     = saved_quote_fn;
    vm->compiler.comptime.comptime_splice_active = saved_splice_active;
    vm->compiler.cur_cleanup_chain      = saved_clean_chain;

    // Resolve this template's own label references against its own labels,
    // then splice the resolved range out of the worklists. Every template
    // label is removed (matched or not) so it stays private.
    //
    // A template goto/label-address that matched a template label is removed
    // too. An *unmatched* ref is a free reference to a label the enclosing
    // context must provide:
    //   - under in_macro_expansion (the common case: Quote() runs from
    //     comptime execution during cc_expand_macros): pull it off the
    //     worklist as well. No parse-time resolve_goto_labels() will ever run
    //     again; cc_resolve_body_label_refs() binds it against the assembled
    //     function body after the whole template is spliced in.
    //   - otherwise (a fragment materialised inline during an ordinary host
    //     parse): keep it on the worklist so that parse's own trailing
    //     resolve_goto_labels() sees it.
    cc_match_goto_labels(vm, vm->compiler.gotos, saved_gotos,
                         vm->compiler.labels, saved_labels,
                         /*warn_into_cleanup=*/true,
                         /*diagnose_undeclared=*/false);
    {
        Node  head_g = {0};
        Node *tail_g = &head_g;
        for (Node *x = vm->compiler.gotos; x && x != saved_gotos;) {
            Node *nx   = node_ctl(x)->goto_next;
            bool  keep = (node_ctl(x)->unique_label == NULL) &&
                         !cc_tooling(vm)->in_macro_expansion;
            if (keep) {
                node_ctl_mut(vm, tail_g)->goto_next = x;
                tail_g            = x;
            }
            x = nx;
        }
        node_ctl_mut(vm, tail_g)->goto_next = saved_gotos;
        vm->compiler.gotos                  = node_ctl(&head_g)->goto_next;
        vm->compiler.labels = saved_labels; // every template label unlinked
    }

    // previously any tokens left over after the single parsed
    // statement/expression were silently discarded -- e.g. an unbraced
    // expression-form template like "a = 1; b = 2" (no trailing ';', so
    // quote_is_stmt() took the expression branch) dropped "b = 2" with no
    // diagnostic. The multi-statement case above is now handled by wrapping
    // in braces before parsing; anything still leaving tokens behind here is
    // a genuine malformed template and should be a compile error, not a
    // silent truncation.
    if (rest && rest->kind != TK_EOF)
        error_tok(vm, rest,
                  "__builtin_quote: unparsed tokens remain after the "
                  "template's %s; wrap a multi-statement template in braces",
                  parsed_as_stmt ? "first statement" : "expression");

    // Comptime calls keep their scope until they expand, after quote_scope is
    // gone: its own calls, and those in the template's blocks.
    quote_rebind_macro_scope(vm, result, quote_scope, quote_scope->next);
    for (Scope *sc = vm->compiler.all_scopes; sc != older_scopes;
         sc = sc->owned_next)
        if (sc->next == quote_scope)
            sc->next = quote_scope->next;

    // 6. Restore outer scope, freeing any hashmap buckets accumulated in the
    //    quote scope (var_map from push_scope, tag_map from struct/enum tags).
    while (vm->compiler.scope != quote_scope->next) {
        hashmap_deinit_borrowed(&vm->compiler.scope->var_map);
        hashmap_deinit_borrowed(&vm->compiler.scope->tag_map);
        vm->compiler.scope = vm->compiler.scope->next;
    }

    if (!result)
        return NULL;

    // 7. Substitute placeholder vars with caller-provided argument nodes
    subst.root = result;
    result     = quote_substitute(&subst, result);
    hashmap_deinit(&subst.placed);

    // 7b. Re-apply parameter casts and validate arity for any ND_FUNCALL nodes
    //     that deferred their checks because a $@k splice placeholder was
    //     present.
    if (splice_mask)
        recheck_spliced_funcalls(vm, result);

    // 8. Re-run add_type so spliced-in types propagate correctly
    add_type(vm, result);

    return result;
}

CC_BUILTIN(__builtin_quote_n, 3);
Node *__builtin_quote_n(const char *tmpl, Node **nodes, int count) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, tmpl, "QuoteN: template");
    if (count > 0)
        reflect_require(vm, nodes, "QuoteN: nodes");
    return quote_core(vm, tmpl, nodes, count);
}

// Scan the raw template string to derive the max splice index referenced,
// without tokenising (avoids double arena allocation in quote_core and lets
// the variadic builtins size their va_arg collection before parsing).
// Handles $N, $$, $@N, and $@ forms. Like the tokenizer it ignores string and
// character literals, comments, and a `$` inside an identifier (`a$1`, `$1x`).
// Shared by __builtin_quote and the comptime argument check.
static bool quote_ident_char(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
           (c >= 'A' && c <= 'Z') || c == '_' || c == '$';
}

int cc_quote_max_index(const char *tmpl) {
    int max_index  = 0;
    int incr_count = 0;

    for (const char *p = tmpl; *p; p++) {
        if (*p == '"' || *p == '\'') {
            char quote = *p++;
            while (*p && *p != '\n' && *p != quote)
                p += *p == '\\' && p[1] && p[1] != '\n' ? 2 : 1;
            if (!*p)
                break;
            continue;
        }
        if (p[0] == '/' && p[1] == '/') {
            while (p[1] && p[1] != '\n')
                p++;
            continue;
        }
        if (p[0] == '/' && p[1] == '*') {
            p += 2;
            while (*p && !(p[0] == '*' && p[1] == '/'))
                p++;
            if (!*p)
                break;
            p++;
            continue;
        }
        if (*p != '$' || (p > tmpl && quote_ident_char(p[-1])))
            continue;
        const char *q = p + 1;
        if (*q == '$') {
            if (quote_ident_char(q[1])) {
                p = q;
                continue;
            }
            // $$ incremental scalar splice
            incr_count++;
            if (incr_count > max_index)
                max_index = incr_count;
            p = q; // skip second $
        } else if (*q == '@') {
            // $@N positional splice or $@ incremental splice
            const char *r = q + 1;
            if (*r >= '1' && *r <= '9') {
                // $@N positional splice
                int idx = 0;
                while (*r >= '0' && *r <= '9') {
                    if (idx < 100000)
                        idx = idx * 10 + (*r - '0');
                    r++;
                }
                if (idx > max_index)
                    max_index = idx;
                p = r - 1; // loop will advance past last digit
            } else {
                // $@ incremental splice
                incr_count++;
                if (incr_count > max_index)
                    max_index = incr_count;
                p = q; // skip @
            }
        } else if (*q >= '1' && *q <= '9') {
            // $N positional scalar splice
            int n = 0;
            while (*q >= '0' && *q <= '9') {
                if (n < 100000)
                    n = n * 10 + (*q - '0');
                q++;
            }
            if (!quote_ident_char(*q) && n > max_index)
                max_index = n;
            p = q - 1; // loop will increment past last digit
        }
        // lone $ followed by anything else: not a splice point, ignore
    }
    return max_index;
}

CC_BUILTIN_VARIADIC(__builtin_quote, 1);
Node *__builtin_quote(const char *tmpl, ...) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, tmpl, "Quote: template");

    int max_index = cc_quote_max_index(tmpl);

    // Collect exactly max_index nodes from va_args
    int   n = (max_index < 64) ? max_index : 64;
    Node *arg_buf[64];
    memset(arg_buf, 0, sizeof(arg_buf));

    va_list ap;
    va_start(ap, tmpl);
    for (int i = 0; i < n; i++)
        arg_buf[i] = va_arg(ap, Node *);
    va_end(ap);

    return quote_core(vm, tmpl, arg_buf, n);
}

// Build a ->next-linked chain from an array of nodes and return the head.
// Useful for constructing the list argument to a $@k splice.
// A single node is a chain of length 1; passing count==0 returns NULL.
CC_BUILTIN(__builtin_node_list, 2);
Node *__builtin_node_list(Node **nodes, int count) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !nodes || count <= 0)
        return NULL;

    reflect_check_no_null(vm, nodes, count, "NodeList: node");
    reflect_check_unique(vm, nodes, count);
    for (int i = 0; i < count; i++)
        reflect_claim(vm, nodes[i], LINK_PENDING, false);
    Node *head = nodes[0];
    Node *cur  = head;
    for (int i = 1; i < count; i++) {
        cur->next = nodes[i];
        cur       = cur->next;
    }
    cur->next = NULL;
    return head;
}

// CopyNode(n): independent deep copy of an expression or statement tree, so a
// macro can link "the same" node into a second list. A first pass refuses what
// cannot be copied before anything is allocated, so a refusal leaves no stray
// local behind; the second pass copies. The copy keeps the original's sharing,
// owns its labels (loops, switches, user labels) and gives every local the
// tree declares, and every compiler temporary it writes, an Obj of its own. A
// temporary the tree only reads (an enclosing VLA's size) stays shared.
typedef struct {
    VirtualMachine *vm;
    HashMap         seen;     // pass 1: nodes already checked
    HashMap         declared; // Obj the tree declares or writes (gets a clone)
    HashMap         types;    // pass 2: Type -> its clone
    Obj           **clones;   // pass 2: every cloned Obj
    int             n_clones, cap_clones;
    HashMap         labels;   // label defined in the tree -> its fresh label
    HashMap         nodes;    // pass 2: node -> its copy
    HashMap         objs;     // pass 2: Obj -> its clone
    Node          **gotos;    // user gotos and &&label in the tree
    int             n_gotos, cap_gotos;
    int             depth;
    bool            needs_fn; // the copy declares or clones a local
    // For copy_node_for_reuse(): a refusal is recorded and the check goes on,
    // and a jump out of the tree keeps its label.
    bool            for_reuse, has_labels, has_locals, has_block;
    const char     *refusal;
} CopyCtx;

static void copy_ctx_free(CopyCtx *cx) {
    hashmap_deinit(&cx->seen);
    hashmap_deinit(&cx->declared);
    hashmap_deinit(&cx->types);
    free(cx->clones);
    hashmap_deinit(&cx->labels);
    hashmap_deinit(&cx->nodes);
    hashmap_deinit(&cx->objs);
    free(cx->gotos);
}

static void copy_node_fail(CopyCtx *cx, const char *msg) {
    if (cx->for_reuse) {
        if (!cx->refusal)
            cx->refusal = arena_format(cx->vm, "%s", msg);
        return;
    }
    copy_ctx_free(cx);
    reflect_link_error(cx->vm, msg);
}

static void copy_node_refuse(CopyCtx *cx, const Node *n,
                                      const char *why) {
    char buf[160];
    snprintf(buf, sizeof buf, "CopyNode cannot copy %s (%s)",
             cc_node_kind_name(n->kind), why);
    copy_node_fail(cx, buf);
}

static bool copy_node_kind_ok(const Node *n) {
    if (n->kind <= ND_LOGOR)
        return true;
    switch (n->kind) {
        case ND_RETURN:
        case ND_IF:
        case ND_FOR:
        case ND_DO:
        case ND_SWITCH:
        case ND_CASE:
        case ND_BLOCK:
        case ND_GOTO:
        case ND_GOTO_EXPR:
        case ND_LABEL:
        case ND_LABEL_VAL:
        case ND_VLA_PTR:
        case ND_FUNCALL:
        case ND_BLOCK_CALL:
        case ND_EXPR_STMT:
        case ND_STMT_EXPR:
        case ND_VAR:
        case ND_NUM:
        case ND_CAST:
        case ND_MEMZERO:
        case ND_CAS:
        case ND_EXCH:
            return true;
        default:
            return false;
    }
}

// Compiler temporaries (`g += 1`, call return buffers) have no source name.
static bool copy_node_is_temp(const Obj *o) {
    return o && o->is_local && o->name && (!o->name[0] || o->name[0] == '.');
}

static void copy_node_define_label(CopyCtx *cx, char *label) {
    cx->has_labels |= label != NULL;
    if (label && !hashmap_get_int(&cx->labels, copy_key(label)))
        hashmap_put_int(&cx->labels, copy_key(label), new_unique_name(cx->vm));
}

static void copy_node_declare(CopyCtx *cx, Obj *v) {
    cx->has_locals |= v->is_local;
    hashmap_put_int(&cx->declared, copy_key(v), v);
}

static void copy_node_check_decls(CopyCtx *cx, Node *n) {
    for (int i = 0; i < node_ctl(n)->decl_var_count; i++) {
        Obj *v = node_ctl(n)->decl_vars[i];
        copy_node_declare(cx, v);
        if (!v->is_local)
            copy_node_refuse(cx, n, "static local; rebuild it");
    }
    if (node_ctl(n)->decl_var_count)
        cx->needs_fn = true;
}

static void copy_node_check(CopyCtx *cx, Node *n);

static void copy_node_check_child(void *cx, Node *n) {
    copy_node_check(cx, n);
}

static void copy_node_check(CopyCtx *cx, Node *n) {
    if (!n || hashmap_get_int(&cx->seen, copy_key(n)))
        return;
    hashmap_put_int(&cx->seen, copy_key(n), (void *)1);
    if (++cx->depth > 4096) {
        copy_node_fail(cx, "CopyNode: tree is nested too deeply");
        cx->depth--;
        return;
    }

    cx->has_block |= n->kind == ND_BLOCK_LITERAL;
    // A comptime call that has yet to expand is copied with its arguments.
    if (!copy_node_kind_ok(n) &&
        !(cx->for_reuse && n->kind == ND_MACRO_CALL))
        copy_node_refuse(cx, n, "this kind of node is not supported");
    if (node_ctl(n)->init_tail)
        copy_node_refuse(cx, n, "this node kind is not supported");
    if (n->is_decl_group)
        copy_node_check_decls(cx, n);
    // A temporary is the copy's own once the tree writes it; a plain read
    // (ND_VAR) of one written elsewhere refers to the enclosing code's.
    Obj *written = n->var;
    if (n->kind == ND_ASSIGN && n->lhs && n->lhs->kind == ND_VAR)
        written = n->lhs->var;
    else if (n->kind == ND_VAR)
        written = NULL;
    if (copy_node_is_temp(written) || node_misc(n)->ret_buffer ||
        node_atom(n)->atomic_addr) {
        if (copy_node_is_temp(written))
            copy_node_declare(cx, written);
        if (node_misc(n)->ret_buffer)
            copy_node_declare(cx, node_misc(n)->ret_buffer);
        if (node_atom(n)->atomic_addr)
            copy_node_declare(cx, node_atom(n)->atomic_addr);
        cx->needs_fn = true;
    }
    if (cx->needs_fn && !cx->vm->compiler.current_fn)
        copy_node_refuse(cx, n, "needs a function context; use WithFn");

    switch (n->kind) {
        case ND_FOR:
        case ND_DO:
        case ND_SWITCH:
            copy_node_define_label(cx, node_ctl(n)->brk_label);
            copy_node_define_label(cx, node_ctl(n)->cont_label);
            break;
        case ND_LABEL:
            copy_node_define_label(cx, node_ctl(n)->unique_label);
            break;
        case ND_GOTO:
        case ND_LABEL_VAL:
            if (node_ctl(n)->label && node_ctl(n)->unique_label) {
                if (cx->n_gotos == cx->cap_gotos) {
                    cx->cap_gotos = cx->cap_gotos ? cx->cap_gotos * 2 : 8;
                    cx->gotos = realloc(cx->gotos,
                                        (size_t)cx->cap_gotos * sizeof(Node *));
                }
                cx->gotos[cx->n_gotos++] = n;
            } else if (cx->for_reuse && node_ctl(n)->label &&
                       !cc_tooling(cx->vm)->in_macro_expansion) {
                copy_node_refuse(cx, n, "goto to a label outside the copy");
            }
            break;
        default:
            break;
    }

    node_children(n, copy_node_check_child, cx);
    cx->depth--;
}

static Node *copy_node_tree(CopyCtx *cx, Node *n);

static Node *copy_node_chain(CopyCtx *cx, Node *head) {
    Node  out = {};
    Node *cur = &out;
    for (; head; head = head->next)
        cur = cur->next = copy_node_tree(cx, head);
    return out.next;
}

static Type *copy_node_type(CopyCtx *cx, Type *ty);

static Obj *copy_node_obj(CopyCtx *cx, Obj *o) {
    if (!o)
        return NULL;
    Obj *c = hashmap_get_int(&cx->objs, copy_key(o));
    if (c)
        return c;
    if (!hashmap_get_int(&cx->declared, copy_key(o)))
        return o;
    VirtualMachine *vm   = cx->vm;
    c                    = arena_alloc(&vm->compiler.parser_arena, sizeof(Obj));
    obj_assign(vm, c, o);
    c->offset            = 0;
    c->objsize_has_alloc = false;
    if (obj_size(c)->objsize_init_assign || obj_size(c)->objsize_derived_from) {
        obj_size_mut(vm, c)->objsize_init_assign  = NULL;
        obj_size_mut(vm, c)->objsize_derived_from = NULL;
    }
    if (obj_attr(c)->cleanup_cur)
        obj_attr_mut(vm, c)->cleanup_cur = NULL;
    c->next                     = vm->compiler.locals;
    vm->compiler.locals         = c;
    hashmap_put_int(&cx->objs, copy_key(o), c);

    if (cx->n_clones == cx->cap_clones) {
        cx->cap_clones = cx->cap_clones ? cx->cap_clones * 2 : 8;
        cx->clones =
            realloc(cx->clones, (size_t)cx->cap_clones * sizeof(Obj *));
    }
    cx->clones[cx->n_clones++] = c;
    c->ty                      = copy_node_type(cx, o->ty);
    return c;
}

// A variable-length type has a runtime size held in an Obj; it is the copy's
// own only when the tree computes that size.
static bool copy_node_type_is_own(CopyCtx *cx, Type *ty) {
    for (Type *t = ty; t; t = t->base) {
        if (t->kind == TY_VLA && type_arr(t)->vla_size &&
            hashmap_get_int(&cx->declared, copy_key(type_arr(t)->vla_size)))
            return true;
        if (t->kind != TY_PTR && t->kind != TY_ARRAY && t->kind != TY_VLA)
            break;
    }
    return false;
}

static Type *copy_node_type(CopyCtx *cx, Type *ty) {
    if (!ty)
        return NULL;
    Type *c = hashmap_get_int(&cx->types, copy_key(ty));
    if (c)
        return c;
    if (!copy_node_type_is_own(cx, ty))
        return ty;
    c = copy_type(cx->vm, ty);
    hashmap_put_int(&cx->types, copy_key(ty), c);
    c->base = copy_node_type(cx, ty->base);
    if (ty->kind == TY_VLA) {
        TypeArr *a  = type_arr_mut(cx->vm, c);
        a->vla_size = copy_node_obj(cx, type_arr(ty)->vla_size);
        a->vla_len  = copy_node_tree(cx, type_arr(ty)->vla_len);
    }
    return c;
}

// A macro call that has not run looks names up where it was written. In the
// copy, the names of cloned locals stand for the clones.
static Scope *copy_node_macro_scope(CopyCtx *cx, Scope *scope) {
    VirtualMachine *vm  = cx->vm;
    Scope          *own = NULL;
    for (Scope *s = scope; s && s->next; s = s->next)
        for (VarScopeNode *v = s->vars; v; v = v->next) {
            if (!v->var || !hashmap_get_int(&cx->declared, copy_key(v->var)))
                continue;
            VarScope *seen = NULL;
            for (Scope *t = scope; t && !seen; t = t->next)
                seen = scope_find_var(t, v->name, v->name_len);
            if (!seen || seen->var != v->var)
                continue; // shadowed
            if (!own) {
                own       = arena_alloc(&vm->compiler.parser_arena, sizeof(Scope));
                *own      = (Scope){.next = scope};
            }
            VarScopeNode *e = arena_alloc(&vm->compiler.parser_arena, sizeof(*e));
            *e              = *v;
            e->var          = copy_node_obj(cx, v->var);
            e->next         = own->vars;
            own->vars       = e;
        }
    return own ? own : scope;
}

static char *copy_node_label(CopyCtx *cx, char *label) {
    char *fresh = label ? hashmap_get_int(&cx->labels, copy_key(label)) : NULL;
    return fresh ? fresh : label;
}

static Node *copy_node_tree(CopyCtx *cx, Node *n) {
    if (!n)
        return NULL;
    Node *c = hashmap_get_int(&cx->nodes, copy_key(n));
    if (c)
        return c;

    c = arena_alloc(&cx->vm->compiler.parser_arena, sizeof(Node));
    node_assign(cx->vm, c, n);
    hashmap_put_int(&cx->nodes, copy_key(n), c);
    c->next         = NULL;
    c->list_link    = LINK_FREE;
    c->is_quote_placed = false;
    if (node_ctl(c)->goto_next || node_ctl(c)->case_next ||
        node_ctl(c)->default_case) {
        node_ctl_mut(cx->vm, c)->goto_next    = NULL;
        node_ctl_mut(cx->vm, c)->case_next    = NULL;
        node_ctl_mut(cx->vm, c)->default_case = NULL;
    }

    switch (n->kind) {
        case ND_FOR:
        case ND_DO:
        case ND_SWITCH:
            node_ctl_mut(cx->vm, c)->brk_label =
                copy_node_label(cx, node_ctl(n)->brk_label);
            node_ctl_mut(cx->vm, c)->cont_label =
                copy_node_label(cx, node_ctl(n)->cont_label);
            break;
        case ND_LABEL:
            node_ctl_mut(cx->vm, c)->unique_label =
                copy_node_label(cx, node_ctl(n)->unique_label);
            break;
        case ND_GOTO:
        case ND_LABEL_VAL:
            // A user label outside the copy is bound again by name where the
            // copy lands (cc_resolve_body_label_refs); break/continue keep
            // their loop.
            node_ctl_mut(cx->vm, c)->unique_label =
                copy_node_label(cx, node_ctl(n)->unique_label);
            if (!cx->for_reuse && node_ctl(n)->label &&
                node_ctl(c)->unique_label == node_ctl(n)->unique_label &&
                !hashmap_get_int(&cx->labels,
                                 copy_key(node_ctl(n)->unique_label)))
                node_ctl_mut(cx->vm, c)->unique_label = NULL;
            break;
        case ND_MACRO_CALL:
            node_misc_mut(cx->vm, c)->macro_scope =
                copy_node_macro_scope(cx, node_misc(n)->macro_scope);
            break;
        default:
            break;
    }

    c->var         = copy_node_obj(cx, n->var);
    if (node_misc(n)->ret_buffer)
        node_misc_mut(cx->vm, c)->ret_buffer =
            copy_node_obj(cx, node_misc(n)->ret_buffer);
    if (node_atom(n)->atomic_addr)
        node_atom_mut(cx->vm, c)->atomic_addr =
            copy_node_obj(cx, node_atom(n)->atomic_addr);
    c->ty           = copy_node_type(cx, n->ty);
    if (node_ctl(n)->cleanup_open)
        node_ctl_mut(cx->vm, c)->cleanup_open =
            copy_node_obj(cx, node_ctl(n)->cleanup_open);
    CleanupVar **cv_tail = &node_ctl_mut(cx->vm, c)->cleanup_vars;
    for (CleanupVar *cv = node_ctl(n)->cleanup_vars; cv; cv = cv->next) {
        CleanupVar *cc =
            arena_alloc(&cx->vm->compiler.parser_arena, sizeof(CleanupVar));
        cc->var        = copy_node_obj(cx, cv->var);
        cc->cleanup_fn = cv->cleanup_fn;
        *cv_tail       = cc;
        cv_tail        = &cc->next;
    }
    *cv_tail = NULL;
    if (node_ctl(n)->decl_var_count) {
        node_ctl_mut(cx->vm, c)->decl_vars =
            arena_alloc(&cx->vm->compiler.parser_arena,
                        (size_t)node_ctl(n)->decl_var_count * sizeof(Obj *));
        for (int i = 0; i < node_ctl(n)->decl_var_count; i++)
            node_ctl(c)->decl_vars[i] =
                copy_node_obj(cx, node_ctl(n)->decl_vars[i]);
    }

    c->lhs = copy_node_tree(cx, n->lhs);
    c->rhs = copy_node_tree(cx, n->rhs);
#define X(f)                                                                   \
    if (node_ctl(n)->f)                                                        \
        node_ctl_mut(cx->vm, c)->f = copy_node_tree(cx, node_ctl(n)->f);
    COPY_NODE_CTL(X)
#undef X
#define X(f)                                                                   \
    if (node_atom(n)->f)                                                       \
        node_atom_mut(cx->vm, c)->f = copy_node_tree(cx, node_atom(n)->f);
    COPY_NODE_ATOM(X)
#undef X
#define X(f)                                                                   \
    if (node_misc(n)->f)                                                       \
        node_misc_mut(cx->vm, c)->f = copy_node_tree(cx, node_misc(n)->f);
    COPY_NODE_MISC(X)
#undef X
    c->body = copy_node_chain(cx, n->body);
    c->args = copy_node_chain(cx, n->args);

    // Codegen finds a switch's cases by node, so the copy needs its own chain.
    if (n->kind == ND_SWITCH) {
        Node *prev = NULL;
        for (Node *k = node_ctl(n)->case_next; k; k = node_ctl(k)->case_next) {
            Node *kc = copy_node_tree(cx, k);
            if (prev)
                node_ctl_mut(cx->vm, prev)->case_next = kc;
            else
                node_ctl_mut(cx->vm, c)->case_next = kc;
            prev = kc;
        }
        node_ctl_mut(cx->vm, c)->default_case =
            copy_node_tree(cx, node_ctl(n)->default_case);
    }
    return c;
}

// The second pass, once copy_node_check() has accepted the tree.
static Node *copy_node_finish(CopyCtx *cx, Node *n) {
    VirtualMachine *vm = cx->vm;
    for (int i = 0; i < cx->n_gotos && !cx->for_reuse; i++) {
        Node *g = cx->gotos[i];
        if (!cc_tooling(vm)->in_macro_expansion &&
            !hashmap_get_int(&cx->labels, copy_key(node_ctl(g)->unique_label)))
            copy_node_refuse(cx, g, "goto to a label outside the copy");
    }
    Node *copy = copy_node_tree(cx, n);
    // The deferred-init marker is matched by node identity (internal.h).
    for (int i = 0; i < cx->n_clones; i++) {
        Obj  *c = cx->clones[i];
        Node *m =
            obj_size(c)->deferred_vla_ptr_init
                ? hashmap_get_int(&cx->nodes, copy_key(obj_size(c)->deferred_vla_ptr_init))
                : NULL;
        if (m)
            obj_size_mut(vm, c)->deferred_vla_ptr_init = m;
    }
    copy_ctx_free(cx);
    return copy;
}

CC_BUILTIN(__builtin_ast_copy_node, 1);
Node *__builtin_ast_copy_node(Node *n) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, n, "CopyNode: node");
    CopyCtx cx = {.vm = vm};
    copy_node_check(&cx, n);
    return copy_node_finish(&cx, n);
}

// A later use of a quoted argument, or one in a block of the template. Labels
// and locals of its own cannot appear twice or belong to two functions, so an
// argument with either is copied. One without stays shared, as does one with
// locals only that cannot be copied, outside a block.
static Node *copy_node_for_reuse(VirtualMachine *vm, Node *n, bool in_block) {
    CopyCtx cx = {.vm = vm, .for_reuse = true};
    copy_node_check(&cx, n);
    if (cx.refusal && (cx.has_labels ||
                       (in_block && (cx.has_locals || cx.has_block)))) {
        copy_ctx_free(&cx);
        error_tok(vm, n->tok, "this macro argument is used %s and needs a copy: %s",
                  in_block ? "in a block" : "twice", cx.refusal);
    }
    if (cx.refusal || !(cx.has_labels || cx.has_locals)) {
        copy_ctx_free(&cx);
        return n;
    }
    return copy_node_finish(&cx, n);
}

// In a block of the template the parser is filling the block's own locals, so
// the copy's belong to it and are not captured.
Node *cccc_quoted_arg_use(VirtualMachine *vm, Node *use) {
    if (vm->compiler.current_fn == cc_tooling(vm)->quote_fn)
        return use;
    Node *arg                           = node_misc(use)->quoted_arg;
    node_misc_mut(vm, use)->quoted_arg  = NULL;
    Node *own                           = copy_node_for_reuse(vm, use, true);
    node_misc_mut(vm, use)->quoted_arg  = arg;
    return own;
}

// ============================================================================
// Type / Declaration Builders
// ============================================================================

// Helper: synthesize a Token for use as a name field in Type/Member.
// The token's loc is an arena-allocated copy of name so it outlives the call.
static Token *reflect_make_name_token(VirtualMachine *vm, const char *name,
                                      int name_len) {
    Token *tok = arena_alloc(&vm->compiler.parser_arena, sizeof(Token));
    memset(tok, 0, sizeof(Token));
    tok->kind = TK_IDENT;
    tok->loc  = arena_strdup(vm, name);
    tok->len  = name_len;
    return tok;
}

// Helper: expose a struct/union/enum type by tag name so FindType(name)
// resolves it. Mirrors push_tag_scope + record_type_name in parse.c.
static void reflect_push_tag_scope(VirtualMachine *vm, const char *name,
                                   int name_len, Type *ty) {
    if (!vm || !vm->compiler.scope)
        return;

    // Insert into tag scope linked list + hashmap
    TagScopeNode *node =
        arena_alloc(&vm->compiler.parser_arena, sizeof(TagScopeNode));
    memset(node, 0, sizeof(TagScopeNode));
    node->name               = arena_strdup(vm, name);
    node->name_len           = name_len;
    node->ty                 = ty;
    node->next               = vm->compiler.scope->tags;
    vm->compiler.scope->tags = node;
    hashmap_put2_borrowed(&vm->compiler.scope->tag_map, node->name,
                          node->name_len, node);

    // Record for type_names list (-M support)
    TypeNameRecord *rec =
        arena_alloc(&vm->compiler.parser_arena, sizeof(TypeNameRecord));
    memset(rec, 0, sizeof(TypeNameRecord));
    rec->ty       = ty;
    rec->name     = node->name;
    rec->name_len = name_len;
    rec->owner_fn = vm->compiler.current_fn;
    rec->is_tag   = true;
    // comptime/reflection-synthesized -- no primary-file token to
    // check provenance against, and it must never be silently dropped from
    // a native build / -M output the way a header-sourced type now is.
    rec->always_emit        = true;
    rec->next               = vm->compiler.type_names;
    vm->compiler.type_names = rec;
}

// Helper: expose a typedef by name so FindType(name) resolves it.
// Mirrors push_scope(...)->type_def = ty + record_type_name in parse.c.
static void reflect_push_typedef_scope(VirtualMachine *vm, const char *name,
                                       int name_len, Type *ty) {
    if (!vm || !vm->compiler.scope)
        return;

    VarScopeNode *node =
        arena_alloc(&vm->compiler.parser_arena, sizeof(VarScopeNode));
    memset(node, 0, sizeof(VarScopeNode));
    node->name               = arena_strdup(vm, name);
    node->name_len           = name_len;
    node->type_def           = ty;
    node->next               = vm->compiler.scope->vars;
    vm->compiler.scope->vars = node;
    hashmap_put2_borrowed(&vm->compiler.scope->var_map, node->name,
                          node->name_len, node);

    // Record for type_names list
    TypeNameRecord *rec =
        arena_alloc(&vm->compiler.parser_arena, sizeof(TypeNameRecord));
    memset(rec, 0, sizeof(TypeNameRecord));
    rec->ty       = ty;
    rec->name     = node->name;
    rec->name_len = name_len;
    rec->owner_fn = vm->compiler.current_fn;
    rec->is_tag   = false;
    // see the matching comment in reflect_push_tag_scope above.
    rec->always_emit        = true;
    rec->next               = vm->compiler.type_names;
    vm->compiler.type_names = rec;
}

// MakeStruct(name) — create and expose a new struct type.
// Fields are added with StructAddField.
CC_BUILTIN(__builtin_ast_make_struct, 1);
Type *__builtin_ast_make_struct(const char *name) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, name, "MakeStruct: name");
    Type *ty       = struct_type(vm);
    int   name_len = (int)strlen(name);
    type_agg_mut(vm, ty)->struct_tag =
        reflect_make_name_token(vm, name, name_len);
    ty->size  = 0;
    ty->align = 1;
    reflect_push_tag_scope(vm, name, name_len, ty);
    return ty;
}

// MakeUnion(name) — create and expose a new union type.
CC_BUILTIN(__builtin_ast_make_union, 1);
Type *__builtin_ast_make_union(const char *name) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, name, "MakeUnion: name");
    Type *ty       = union_type(vm);
    int   name_len = (int)strlen(name);
    type_agg_mut(vm, ty)->struct_tag =
        reflect_make_name_token(vm, name, name_len);
    ty->size  = 0;
    ty->align = 1;
    reflect_push_tag_scope(vm, name, name_len, ty);
    return ty;
}

// StructAddField(ty, name, field_type) — append a field to a struct or
// union type and recompute the aggregate size/alignment.
CC_BUILTIN(__builtin_ast_struct_add_field, 3);
Type *__builtin_ast_struct_add_field(Type *ty, const char *name,
                                     Type *field_type) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, ty, "StructAddField: struct type");
    reflect_require(vm, name, "StructAddField: name");
    reflect_require(vm, field_type, "StructAddField: field type");
    if (ty->kind != TY_STRUCT && ty->kind != TY_UNION)
        reflect_link_error(vm, "StructAddField: type is not a struct or union");
    if (type_holds_by_value(field_type, ty))
        reflect_link_error(vm, "struct would contain itself");

    int     name_len = (int)strlen(name);

    Member *mem      = arena_alloc(&vm->compiler.parser_arena, sizeof(Member));
    memset(mem, 0, sizeof(Member));
    mem->ty    = field_type;
    mem->name  = reflect_make_name_token(vm, name, name_len);
    mem->align = field_type->align;

    // Append to the end of the members list to maintain declaration order
    if (!type_agg(ty)->members) {
        type_agg_mut(vm, ty)->members = mem;
    } else {
        Member *last = type_agg(ty)->members;
        while (last->next)
            last = last->next;
        last->next = mem;
    }

    // Recompute layout for all fields from scratch
    if (ty->kind == TY_STRUCT) {
        int bits      = 0;
        int new_align = 1;
        for (Member *m = type_agg(ty)->members; m; m = m->next) {
            bits       = reflect_align_to(bits, m->align * 8);
            m->offset  = bits / 8;
            bits      += m->ty->size * 8;
            if (new_align < m->align)
                new_align = m->align;
        }
        ty->align = new_align;
        ty->size  = reflect_align_to(bits, ty->align * 8) / 8;
        if (ty->size == 0)
            ty->size = 1; // empty struct -> 1 byte
    } else {
        // Union: all members at offset 0, size = max member size
        int new_size  = 0;
        int new_align = 1;
        for (Member *m = type_agg(ty)->members; m; m = m->next) {
            m->offset = 0;
            if (new_align < m->align)
                new_align = m->align;
            if (new_size < m->ty->size)
                new_size = m->ty->size;
        }
        ty->align = new_align;
        ty->size  = reflect_align_to(new_size, new_align);
        if (ty->size == 0)
            ty->size = 1;
    }

    return ty;
}

// MakeEnum(name) — create and expose a new enum type.
// Constants are added with EnumAddConstant.
CC_BUILTIN(__builtin_ast_make_enum, 1);
Type *__builtin_ast_make_enum(const char *name) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, name, "MakeEnum: name");
    Type *ty       = enum_type(vm);
    int   name_len = (int)strlen(name);
    type_agg_mut(vm, ty)->enum_tag =
        reflect_make_name_token(vm, name, name_len);
    reflect_push_tag_scope(vm, name, name_len, ty);
    return ty;
}

// EnumAddConstant(ty, name, value) — add a named constant to an enum
// type and expose it as an integer constant in current scope.
CC_BUILTIN(__builtin_ast_enum_add_constant, 3);
void __builtin_ast_enum_add_constant(Type *ty, const char *name,
                                     int64_t value) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    reflect_require(vm, ty, "EnumAddConstant: type");
    reflect_require(vm, name, "EnumAddConstant: name");
    if (ty->kind != TY_ENUM)
        reflect_link_error(vm, "EnumAddConstant: type is not an enum");

    int name_len = (int)strlen(name);

    // Append constant to type's enum_constants list
    EnumConstant *ec =
        arena_alloc(&vm->compiler.parser_arena, sizeof(EnumConstant));
    memset(ec, 0, sizeof(EnumConstant));
    ec->name  = arena_strdup(vm, name);
    ec->value = value;
    if (!type_agg(ty)->enum_constants) {
        type_agg_mut(vm, ty)->enum_constants = ec;
    } else {
        EnumConstant *last = type_agg(ty)->enum_constants;
        while (last->next)
            last = last->next;
        last->next = ec;
    }

    // Expose as a compile-time integer constant in current scope
    // (mirrors the push_scope + enum_ty/enum_val assignment in parse.c:1137)
    if (!vm->compiler.scope)
        return;
    VarScopeNode *sc =
        arena_alloc(&vm->compiler.parser_arena, sizeof(VarScopeNode));
    memset(sc, 0, sizeof(VarScopeNode));
    sc->name                 = arena_strdup(vm, name);
    sc->name_len             = name_len;
    sc->enum_ty              = ty;
    sc->enum_val             = value;
    sc->next                 = vm->compiler.scope->vars;
    vm->compiler.scope->vars = sc;
    hashmap_put2_borrowed(&vm->compiler.scope->var_map, sc->name, sc->name_len,
                          sc);
}

// MakeTypedef(name, underlying) — register name as a typedef alias for
// underlying so that FindType(name) and C code can use it.
CC_BUILTIN(__builtin_ast_make_typedef, 2);
Type *__builtin_ast_make_typedef(const char *name, Type *underlying) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, name, "MakeTypedef: name");
    reflect_require(vm, underlying, "MakeTypedef: type");
    int name_len = (int)strlen(name);
    Token *name_tok = reflect_make_name_token(vm, name, name_len);
    Type  *ty       = underlying;
    // Same shape as parse_typedef: a scalar alias gets its own Type so the
    // shared singleton keeps no name; an aggregate keeps its identity.
    if (ty->kind != TY_STRUCT && ty->kind != TY_UNION && ty->kind != TY_ENUM) {
        ty                                 = copy_type(vm, ty);
        type_agg_mut(vm, ty)->typedef_name = name_tok;
    } else if (!type_tag_token(ty) && !type_agg(ty)->typedef_name) {
        type_agg_mut(vm, ty)->typedef_name = name_tok;
    }
    reflect_push_typedef_scope(vm, name, name_len, ty);
    return ty;
}

// ============================================================================
// Comptime Variable Access
// ============================================================================

static ComptimeVar *find_comptime_var(VirtualMachine *vm, const char *name) {
    size_t len = strlen(name);
    for (ComptimeVar *cv = vm->compiler.comptime.comptime_vars; cv; cv = cv->next) {
        if (strlen(cv->name) == len && strncmp(cv->name, name, len) == 0)
            return cv;
    }
    return NULL;
}

// The evaluated comptime variable `name` for the builtin `who`; scalar
// getters want a scalar, GetComptimeMember wants a struct.
static ComptimeVar *reflect_comptime_var(VirtualMachine *vm, const char *who,
                                         const char *name, bool want_struct) {
    char msg[192];
    if (!name) {
        snprintf(msg, sizeof msg, "%s: name is NULL", who);
        reflect_link_error(vm, msg);
    }
    ComptimeVar *cv = find_comptime_var(vm, name);
    if (!cv) {
        snprintf(msg, sizeof msg, "%s: no comptime variable '%s'", who, name);
        reflect_link_error(vm, msg);
    }
    if (!cv->is_evaluated) {
        snprintf(msg, sizeof msg, "%s: comptime variable '%s' is not evaluated",
                 who, name);
        reflect_link_error(vm, msg);
    }
    if (cv->is_struct != want_struct) {
        snprintf(msg, sizeof msg, "%s: '%s' is %s; use %s", who, name,
                 want_struct ? "not a struct" : "a struct",
                 want_struct ? "GetComptimeVar" : "GetComptimeMember");
        reflect_link_error(vm, msg);
    }
    return cv;
}

CC_BUILTIN(__builtin_get_comptime_int, 1);
int64_t __builtin_get_comptime_int(const char *name) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return 0;
    ComptimeVar *cv =
        reflect_comptime_var(vm, "GetComptimeInt", name, false);
    return cv->is_float ? (int64_t)cv->float_val : cv->int_val;
}

CC_BUILTIN_DOUBLE(__builtin_get_comptime_float, 1);
double __builtin_get_comptime_float(const char *name) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return 0.0;
    ComptimeVar *cv =
        reflect_comptime_var(vm, "GetComptimeFloat", name, false);
    return cv->is_float ? cv->float_val : (double)cv->int_val;
}

CC_BUILTIN(__builtin_get_comptime_var, 1);
Node *__builtin_get_comptime_var(const char *name) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    ComptimeVar *cv =
        reflect_comptime_var(vm, "GetComptimeVar", name, false);
    if (cv->is_float)
        return __builtin_ast_float_literal(cv->float_val);
    return __builtin_ast_int_literal(cv->int_val);
}

CC_BUILTIN(__builtin_get_comptime_ptr, 1);
Node *__builtin_get_comptime_ptr(const char *name) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, name, "GetComptimePtr: name");
    ComptimeVar *cv = find_comptime_var(vm, name);
    if (!cv || !cv->is_evaluated || !cv->ptr_obj) {
        char msg[192];
        snprintf(msg, sizeof msg,
                 cv ? "GetComptimePtr: '%s' has no addressable copy"
                    : "GetComptimePtr: no comptime variable '%s'",
                 name);
        reflect_link_error(vm, msg);
    }

    Node *var  = alloc_node(vm, ND_VAR);
    var->var   = cv->ptr_obj;
    var->ty    = cv->ptr_obj->ty;

    Node *addr = alloc_node(vm, ND_ADDR);
    addr->lhs  = var;
    add_type(vm, addr);
    return addr;
}

CC_BUILTIN(__builtin_get_comptime_member, 2);
Node *__builtin_get_comptime_member(const char *var_name, const char *field) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, field, "GetComptimeMember: field");
    ComptimeVar *cv = reflect_comptime_var(vm, "GetComptimeMember", var_name,
                                           true);
    size_t flen = strlen(field);
    for (ComptimeVarMember *m = cv->members; m; m = m->next) {
        if (m->name && strlen(m->name) == flen &&
            strncmp(m->name, field, flen) == 0) {
            if (m->is_float)
                return __builtin_ast_float_literal(m->float_val);
            return __builtin_ast_int_literal(m->int_val);
        }
    }
    char msg[192];
    snprintf(msg, sizeof msg, "GetComptimeMember: '%s' has no member '%s'",
             var_name, field);
    reflect_link_error(vm, msg);
}

CC_BUILTIN(__builtin_get_constexpr_value, 1);
Node *__builtin_get_constexpr_value(const char *name) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    reflect_require(vm, name, "ConstexprValue: name");
    Obj *obj = (Obj *)__builtin_ast_find_global(name);
    if (!obj || !obj->is_constexpr || !obj_init(obj)->init_expr) {
        char msg[192];
        snprintf(msg, sizeof msg,
                 "ConstexprValue: '%s' is not a constexpr global", name);
        reflect_link_error(vm, msg);
    }
    if (obj->ty->kind >= TY_FLOAT)
        return __builtin_ast_float_literal(cc_eval_double(vm, obj_init(obj)->init_expr));
    return __builtin_ast_int_literal(cc_eval(vm, obj_init(obj)->init_expr));
}
