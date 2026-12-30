// What a compiled program declares, for a host that makes bindings to it.

#include "frontend.h"
#include "parse_internal.h"
#include "host.h"
#include "vm_runtime.h"

typedef struct {
    VirtualMachine *vm;
    CcDeclaration  *data;
    int             len, cap;
    // The functions that comptime code made, by name. The parser sees one
    // through a forward declaration, which has neither its body nor its place.
    HashMap         generated;
} List;

static char *copy_name(VirtualMachine *vm, const char *s, int len) {
    char *p = arena_alloc(&vm->compiler.parser_arena, (size_t)len + 1);
    memcpy(p, s, len);
    p[len] = '\0';
    return p;
}

static char *token_name(VirtualMachine *vm, Token *tok) {
    return tok ? copy_name(vm, tok->loc, tok->len) : NULL;
}

static CcDeclaration *add(List *l, CcDeclarationKind kind, const char *name,
                          int name_len, Token *at, Type *ty) {
    if (l->len == l->cap) {
        l->cap  = l->cap ? l->cap * 2 : 256;
        l->data = realloc(l->data, (size_t)l->cap * sizeof *l->data);
        if (!l->data)
            error("out of memory for the program's declarations");
    }
    CcDeclaration *d = &l->data[l->len++];
    *d = (CcDeclaration){.name = copy_name(l->vm, name, name_len),
                         .file = at->file->name,
                         .line = at->line_no,
                         .type = (const CcType *)ty,
                         .kind = kind};
    return d;
}

// `#pragma once` text, a builtin and the like have no place in a file.
static bool has_place(Token *tok) {
    return tok && tok->file && tok->file->name;
}

static void add_name(List *l, VarScopeNode *n) {
    if (n->type_def || n->enum_ty) {
        if (!has_place(n->tok))
            return;
        CcDeclaration *d =
            add(l, n->type_def ? CC_DECLARATION_TYPEDEF
                               : CC_DECLARATION_ENUMERATOR,
                n->name, n->name_len, n->tok, n->type_def ? n->type_def
                                                          : n->enum_ty);
        if (n->enum_ty)
            d->integer = n->enum_val;
        return;
    }
    Obj *o = n->var;
    if (!o || o->is_implicit || o->is_hidden_builtin || *n->name == '.')
        return;
    Token *at  = o->tok;
    Obj   *def = o->is_function && !o->is_definition
                     ? hashmap_get(&l->generated, o->name)
                     : NULL;
    if (def) {
        o  = def;
        at = obj_fn(def)->gen_site;
    }
    if (!has_place(at))
        return;
    CcDeclaration *d = add(l, o->is_function ? CC_DECLARATION_FUNCTION
                                             : CC_DECLARATION_VARIABLE,
                           n->name, n->name_len, at, o->ty);
    d->has_body  = o->is_definition;
    d->is_static = o->is_static;
    d->symbol    = obj_attr(o)->asm_label;
}

// An operator of a constant expression that cannot change anything.
static bool is_plain_operator(Token *tok) {
    static const char *const ops[] = {
        "(",  ")",  "+",  "-",  "*",  "/",  "%",  "&",  "|", "^", "~", "!",
        "<<", ">>", "<",  ">",  "<=", ">=", "==", "!=", "&&", "||", "?", ":"};
    for (size_t i = 0; i < sizeof ops / sizeof *ops; i++)
        if (equal(tok, ops[i]))
            return true;
    return false;
}

static bool may_be_constant(VirtualMachine *vm, Token *tok) {
    if (tok->kind == TK_EOF)
        return false;
    for (; tok->kind != TK_EOF; tok = tok->next) {
        if (tok->kind == TK_NUM ||
            (tok->kind == TK_PUNCT && is_plain_operator(tok)))
            continue;
        if (tok->kind == TK_IDENT) {
            VarScope *vs = find_var(vm, tok);
            if (vs && (vs->type_def || vs->enum_ty))
                continue;
            return false;
        }
        // A tag could be declared here, and typeof takes any expression.
        if (tok->kind != TK_KEYWORD || equal(tok, "struct") ||
            equal(tok, "union") || equal(tok, "enum") || equal(tok, "typeof") ||
            equal(tok, "__typeof__") || equal(tok, "typeof_unqual"))
            return false;
        if (!equal(tok, "sizeof") && !is_typename(vm, tok))
            return false;
    }
    return true;
}

static bool string_value(VirtualMachine *vm, Token *tok, CcDeclaration *d) {
    int len = 0;
    for (Token *t = tok; t->kind != TK_EOF; t = t->next) {
        if (t->kind != TK_STR || t->lit->ty->base->size != 1)
            return false;
        len += t->lit->ty->array_len - 1;
    }
    if (tok->kind == TK_EOF)
        return false;
    char *s = arena_alloc(&vm->compiler.parser_arena, (size_t)len + 1), *p = s;
    for (Token *t = tok; t->kind != TK_EOF; t = t->next) {
        memcpy(p, t->lit->str, t->lit->ty->array_len - 1);
        p += t->lit->ty->array_len - 1;
    }
    *p        = '\0';
    d->string = s;
    d->type   = (const CcType *)array_of(vm, ty_char, len + 1);
    return true;
}

static void read_value(VirtualMachine *vm, CcDeclaration *d) {
    Token *tok = tokenize_string(vm, d->file, d->name);
    tok        = cc_expand_macros_only(vm, tok);
    if (string_value(vm, tok, d) || !may_be_constant(vm, tok))
        return;
    Node *node = conditional(vm, &tok, tok);
    if (tok->kind != TK_EOF)
        return;
    add_type(vm, node);
    if (is_integer(node->ty) && node->ty->size <= 8 && is_const_expr(vm, node))
        d->integer = eval(vm, node);
    else if (is_flonum(node->ty))
        d->real = node->ty->kind == TY_FLOAT ? (float)eval_double(vm, node)
                                             : eval_double(vm, node);
    else
        return;
    if (!vm->error_count)
        d->type = (const CcType *)node->ty;
}

static void add_macro(void *user, char *name, Token *at,
                      bool is_function_like) {
    List *l = user;
    if (has_place(at) && at->line_no > 0)
        add(l, CC_DECLARATION_MACRO, name, (int)strlen(name), at, NULL)
            ->is_function_like = is_function_like;
}

static void read_job(void *p) {
    List           *l     = p;
    VirtualMachine *vm    = l->vm;
    Scope          *scope = vm->compiler.scope;
    for (Obj *o = vm->compiler.globals; o; o = o->next)
        if (o->is_macro_generated && o->is_function && o->is_definition &&
            obj_fn(o)->gen_site && !hashmap_get(&l->generated, o->name))
            hashmap_put(&l->generated, o->name, o);
    for (VarScopeNode *n = scope->vars; n; n = n->next)
        // A name declared again has more than one node.
        if ((VarScope *)n == scope_find_var(scope, n->name, n->name_len))
            add_name(l, n);
    for (TagScopeNode *n = scope->tags; n; n = n->next) {
        const TypeAgg *agg = type_agg(n->ty);
        Token         *at  = agg->struct_tag ? agg->struct_tag : agg->enum_tag;
        if (has_place(at) &&
            hashmap_get2(&scope->tag_map, n->name, n->name_len) == n)
            add(l, CC_DECLARATION_TAG, n->name, n->name_len, at, n->ty);
    }
    for (int i = 0, j = l->len - 1; i < j; i++, j--) {
        CcDeclaration d = l->data[i];
        l->data[i]      = l->data[j];
        l->data[j]      = d;
    }

    volatile int i = l->len;
    cc_foreach_macro(vm, add_macro, l);
    jmp_buf *outer = vm->error_jmp_buf;
    jmp_buf  jb;
    setjmp(jb); // comes back after a macro that is no expression
    vm->error_jmp_buf = &jb;
    while (i < l->len) {
        CcDeclaration *d = &l->data[i++];
        cc_clear_errors(vm);
        if (!d->is_function_like && !cc_macro_has_effect(vm, d->name))
            read_value(vm, d);
    }
    vm->error_jmp_buf = outer;
}

static void read_declarations(VirtualMachine *vm) {
    List             l        = {.vm = vm};
    CompileError    *errors   = vm->errors, *tail = vm->errors_tail;
    int              count    = vm->error_count;
    int              warned   = vm->warning_count;
    char            *message  = vm->error_message;
    bool             collect  = vm->collect_errors;
    uint64_t         warnings = vm->compiler.warnings;
    VirtualMachine  *embed    = cc_embed_vm;
    vm->collect_errors        = true;
    vm->compiler.warnings     = 0;
    cc_embed_vm               = vm;
    cc_on_large_stack(vm, read_job, &l);
    hashmap_deinit(&l.generated);
    cc_embed_vm                    = embed;
    vm->compiler.warnings          = warnings;
    vm->collect_errors             = collect;
    vm->errors                     = errors;
    vm->errors_tail                = tail;
    vm->error_count                = count;
    vm->warning_count              = warned;
    vm->error_message              = message;
    vm->compiler.declarations      = l.data;
    vm->compiler.declaration_count = l.len;
    vm->compiler.declarations_read = true;
}

void cc_forget_declarations(VirtualMachine *vm) {
    free(vm->compiler.declarations);
    vm->compiler.declarations      = NULL;
    vm->compiler.declaration_count = 0;
    vm->compiler.declarations_read = false;
}

int cc_declaration_count(VirtualMachine *vm) {
    if (!vm || !vm->has_program)
        return 0;
    if (!vm->compiler.declarations_read) {
        CcHostEntry host = cccc_host_enter(vm);
        read_declarations(vm);
        cccc_host_leave(vm, host);
    }
    return vm->compiler.declaration_count;
}

bool cc_get_declaration(VirtualMachine *vm, int index, CcDeclaration *out) {
    if (index < 0 || index >= cc_declaration_count(vm) || !out)
        return false;
    *out = vm->compiler.declarations[index];
    return true;
}

static int type_kind(const Type *ty) {
    switch (ty->kind) {
        case TY_VOID:
            return CC_TYPE_VOID;
        case TY_BOOL:
            return CC_TYPE_BOOL;
        case TY_CHAR:
        case TY_SHORT:
        case TY_INT:
        case TY_LONG:
        case TY_ENUM:
            return CC_TYPE_INTEGER;
        case TY_FLOAT:
        case TY_DOUBLE:
        case TY_LDOUBLE:
            return CC_TYPE_FLOAT;
        case TY_PTR:
        case TY_NULLPTR_T:
            return CC_TYPE_POINTER;
        case TY_ARRAY:
            return ty->is_vector ? CC_TYPE_OTHER : CC_TYPE_ARRAY;
        case TY_STRUCT:
            return CC_TYPE_STRUCT;
        case TY_UNION:
            return CC_TYPE_UNION;
        case TY_FUNC:
            return CC_TYPE_FUNCTION;
        default:
            return CC_TYPE_OTHER;
    }
}

bool cc_get_type(VirtualMachine *vm, const CcType *type, CcTypeInfo *out) {
    Type *ty = (Type *)type;
    if (!vm || !ty || !out)
        return false;
    int  kind      = type_kind(ty);
    bool aggregate = kind == CC_TYPE_STRUCT || kind == CC_TYPE_UNION;
    bool function  = kind == CC_TYPE_FUNCTION;
    *out = (CcTypeInfo){.base  = (const CcType *)(function ? ty->return_ty
                                                           : ty->base),
                        .size  = ty->size > 0 && !function ? ty->size : 0,
                        .align = ty->align,
                        .kind  = kind,
                        .is_unsigned = ty->is_unsigned,
                        .is_char     = ty->kind == TY_CHAR &&
                                   !ty->is_signed_char && !ty->is_unsigned,
                        .is_const    = ty->is_const,
                        .is_variadic = ty->is_variadic,
                        .is_complete = ty->size >= 0};
    if (aggregate || ty->kind == TY_ENUM) {
        const TypeAgg *agg = type_agg(ty);
        Token   *tag = aggregate ? agg->struct_tag : agg->enum_tag;
        out->name    = token_name(vm, tag ? tag : agg->typedef_name);
    }
    if (aggregate)
        for (Member *m = type_agg(ty)->members; m; m = m->next)
            out->count++;
    else if (function)
        for (Type *p = ty->params; p; p = p->next)
            out->count++;
    else if (kind == CC_TYPE_ARRAY)
        out->count = ty->array_len;
    return true;
}

bool cc_get_member(VirtualMachine *vm, const CcType *type, int index,
                   CcMember *out) {
    Type *ty   = (Type *)type;
    int   kind = vm && ty && out && index >= 0 ? type_kind(ty) : CC_TYPE_OTHER;
    if (kind == CC_TYPE_FUNCTION) {
        Type *p = ty->params;
        while (p && index--)
            p = p->next;
        if (!p)
            return false;
        *out = (CcMember){.name = token_name(vm, p->param_name),
                          .type = (const CcType *)p};
        return true;
    }
    if (kind != CC_TYPE_STRUCT && kind != CC_TYPE_UNION)
        return false;
    Member *m = type_agg(ty)->members;
    while (m && index--)
        m = m->next;
    if (!m)
        return false;
    *out = (CcMember){.name       = token_name(vm, m->name),
                      .type       = (const CcType *)m->ty,
                      .offset     = m->offset,
                      .bit_offset = m->is_bitfield ? m->bit_offset : 0,
                      .bit_width  = m->is_bitfield ? m->bit_width : 0};
    return true;
}
