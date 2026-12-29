// C operators bound to functions with [[cccc::operator("+")]], for struct and
// union operands.

#include "./host.h"
#include "./parse_internal.h"

typedef struct OverloadDef {
    struct OverloadDef *next;
    const char         *sym;
    Obj                *fn;
    Type *lhs, *rhs;         // the operands; rhs is NULL for a unary operator
    bool  lhs_addr, rhs_addr; // taken by address, through a pointer parameter
} OverloadDef;

// Longest first where one starts another.
static const char *const symbols[] = {
    "<=>", "[]", "<<", ">>", "==", "!=", "<=", ">=", "<", ">",
    "+",   "-",  "*",  "/",  "%",  "&",  "|",  "^",  "~", "!"};

const char *cc_overloadable_operator(const char *s) {
    for (size_t i = 0; i < sizeof symbols / sizeof *symbols; i++)
        if (!strcmp(s, symbols[i]))
            return symbols[i];
    return NULL;
}

static bool is_sym(const char *a, const char *b) { return !strcmp(a, b); }

static bool is_unary_only(const char *sym) {
    return is_sym(sym, "~") || is_sym(sym, "!");
}

static bool is_relational(const char *sym) {
    return is_sym(sym, "<") || is_sym(sym, "<=") || is_sym(sym, ">") ||
           is_sym(sym, ">=");
}

static bool is_comparison(const char *sym) {
    return is_relational(sym) || is_sym(sym, "==") || is_sym(sym, "!=") ||
           is_sym(sym, "<=>");
}

// The operator that stands in for `sym`, or NULL.
static const char *fallback(const char *sym) {
    return is_sym(sym, "!=") ? "==" : is_relational(sym) ? "<=>" : NULL;
}

// ---------------------------------------------------------------------------
// Definitions
// ---------------------------------------------------------------------------

static Type *operand_type(VirtualMachine *vm, Type *param, bool *by_addr) {
    *by_addr = param->kind == TY_PTR && is_struct_or_union(param->base);
    return unqualified(vm, *by_addr ? param->base : param);
}

// The next overload visible after `d`, starting in *sc. A definition is seen in
// its own input file; comptime code sees its own.
static OverloadDef *next_overload(VirtualMachine *vm, Scope **sc,
                                  OverloadDef *d) {
    if (d)
        d = d->next;
    while (!d && *sc) {
        *sc = vm->compiler.comptime.in_macro_mode &&
                      *sc == vm->compiler.comptime.macro_file_scope
                  ? NULL
                  : (*sc)->next;
        d   = *sc ? (*sc)->overloads : NULL;
    }
    return d;
}

#define EACH_OVERLOAD(d)                                                       \
    Scope *sc_ = vm->compiler.scope;                                           \
    for (OverloadDef *d = sc_ ? sc_->overloads : NULL;                         \
         d || (d = next_overload(vm, &sc_, NULL));                             \
         d = next_overload(vm, &sc_, d))

static bool same_function(const OverloadDef *a, const OverloadDef *b) {
    return !strcmp(a->fn->name, b->fn->name);
}

static void check_result(VirtualMachine *vm, const OverloadDef *def,
                         Token *tok) {
    Type *ret = def->fn->ty->return_ty;
    if (is_comparison(def->sym) && !is_integer(ret))
        error_tok(vm, tok, "operator \"%s\" must return an integer or bool",
                  def->sym);
    // `a < b` is `(a <=> b) < 0`.
    if (is_sym(def->sym, "<=>") && (ret->is_unsigned || ret->kind == TY_BOOL))
        error_tok(vm, tok, "operator \"<=>\" must return a signed integer");
    if (is_sym(def->sym, "!") && !is_numeric(ret) && ret->kind != TY_PTR)
        error_tok(vm, tok, "operator \"!\" must return a scalar");
    if (is_sym(def->sym, "[]") &&
        (ret->kind != TY_PTR || ret->base->kind == TY_VOID ||
         ret->base->kind == TY_FUNC))
        error_tok(vm, tok,
                  "operator \"[]\" must return a pointer to the element");
}

void cc_bind_overload(VirtualMachine *vm, Obj *fn, const char *sym,
                      Token *tok) {
    Type *ty     = fn->ty;
    Type *first  = ty->params;
    Type *second = first ? first->next : NULL;
    bool  either = is_sym(sym, "+") || is_sym(sym, "-");
    bool  one    = first && !second;
    if (ty->is_variadic || !first || (second && second->next) ||
        (is_unary_only(sym) ? !one : one && !either))
        error_tok(vm, tok, "operator \"%s\" needs a function of %s", sym,
                  is_unary_only(sym) ? "1 parameter"
                  : either           ? "1 or 2 parameters"
                                     : "2 parameters");

    OverloadDef def = {.sym = sym, .fn = fn};
    def.lhs         = operand_type(vm, first, &def.lhs_addr);
    if (second)
        def.rhs = operand_type(vm, second, &def.rhs_addr);
    bool left = is_struct_or_union(def.lhs);
    if (is_sym(sym, "[]") && !left)
        error_tok(vm, tok,
                  "operator \"[]\" needs a struct or union as its first "
                  "parameter, or a pointer to one");
    if (!left && !(second && is_struct_or_union(def.rhs)))
        error_tok(vm, tok,
                  "operator \"%s\" needs a parameter that is a struct or "
                  "union, or a pointer to one",
                  sym);
    check_result(vm, &def, tok);

    EACH_OVERLOAD(d) {
        if (d->sym != sym || !d->rhs != !def.rhs ||
            !is_compatible(d->lhs, def.lhs) ||
            (d->rhs && !is_compatible(d->rhs, def.rhs)))
            continue;
        if (d->fn == fn)
            return;
        if (same_function(d, &def)) // redefined in the REPL or by `fix`
            break;
        error_tok(vm, tok,
                  "operator \"%s\" is already defined for these operands, by "
                  "'%s'",
                  sym, obj_display_name(d->fn));
    }
    if (def.rhs && is_compatible(def.lhs, def.rhs))
        cc_check_missed_lookup(vm, def.lhs, sym, false, tok);
    OverloadDef *kept = arena_alloc(&vm->compiler.parser_arena, sizeof *kept);
    *kept             = def;
    kept->next        = vm->compiler.scope->overloads;
    vm->compiler.scope->overloads = kept;
    vm->compiler.has_overloads    = true;
}

Obj *cc_type_operator(VirtualMachine *vm, Type *ty, const char *sym,
                      Token *tok) {
    Type *want = unqualified(vm, ty);
    EACH_OVERLOAD(d)
        if (is_sym(d->sym, sym) && d->rhs && is_compatible(d->lhs, want) &&
            is_compatible(d->rhs, want))
            return d->fn;
    if (ty->size >= 0)
        cc_note_missed_lookup(vm, ty, sym, false, tok);
    return NULL;
}

// ---------------------------------------------------------------------------
// Uses
// ---------------------------------------------------------------------------

// Whether an argument of n's type converts to `to` as in a call.
static bool converts(VirtualMachine *vm, Node *n, Type *to) {
    Type *from = n->ty;
    if (is_struct_or_union(from) || is_struct_or_union(to) || from->is_vector ||
        to->is_vector)
        return false;
    bool from_number = is_numeric(from) || is_float16(from);
    if (is_numeric(to) || is_float16(to))
        return from_number || (to->kind == TY_BOOL && from->base);
    if (to->kind != TY_PTR)
        return false;
    if (from->kind == TY_NULLPTR_T || (from_number && is_null_ptr_const(vm, n)))
        return true;
    Type *base = from->kind == TY_FUNC ? from : from->base;
    return base && (base->kind == TY_VOID || to->base->kind == TY_VOID ||
                    is_compatible(unqualified(vm, base),
                                  unqualified(vm, to->base)));
}

static bool same_operand(VirtualMachine *vm, Node *n, Type *want) {
    Type *ty = unqualified(vm, n->ty);
    if (ty->kind == TY_ARRAY && want->kind == TY_PTR)
        ty = pointer_to(vm, ty->base);
    return is_compatible(ty, want);
}

static bool operand_fits(VirtualMachine *vm, Node *n, Type *want,
                         bool convert) {
    return same_operand(vm, n, want) || (convert && converts(vm, n, want));
}

static char *describe(VirtualMachine *vm, const OverloadDef *d) {
    char *l = cc_type_spelling(vm, d->fn->ty->params);
    return d->rhs ? arena_format(vm, "%s(%s, %s)", obj_display_name(d->fn), l,
                                 cc_type_spelling(vm, d->fn->ty->params->next))
                  : arena_format(vm, "%s(%s)", obj_display_name(d->fn), l);
}

// The function for these operands, or NULL. With `convert`, an operand that is
// not a struct or union may convert, if that leaves one function.
static OverloadDef *find(VirtualMachine *vm, const char *sym, Node *lhs,
                         Node *rhs, bool convert, Token *tok) {
    OverloadDef *found = NULL;
    char        *many  = NULL;
    EACH_OVERLOAD(d) {
        if (!is_sym(d->sym, sym) || !d->rhs != !rhs ||
            !operand_fits(vm, lhs, d->lhs, convert) ||
            (rhs && !operand_fits(vm, rhs, d->rhs, convert)) ||
            (found && same_function(found, d)))
            continue;
        if (!convert)
            return d;
        if (found)
            many = arena_format(vm, "%s, %s", describe(vm, d),
                                many ? many : describe(vm, found));
        else
            found = d;
    }
    if (many)
        error_tok(vm, tok,
                  "operator \"%s\" is ambiguous for '%s' and '%s'; it could "
                  "call %s",
                  sym, cc_type_spelling(vm, lhs->ty),
                  cc_type_spelling(vm, rhs->ty), many);
    return found;
}

static bool takes_struct(VirtualMachine *vm, const OverloadDef *d, Node *n) {
    return is_struct_or_union(n->ty) &&
           (same_operand(vm, n, d->lhs) || same_operand(vm, n, d->rhs));
}

// An error when functions for `sym` take one of these structs, but not these
// two operands in this order.
static void reject_operands(VirtualMachine *vm, const char *sym, Node *lhs,
                            Node *rhs, Token *tok) {
    char *list = NULL;
    EACH_OVERLOAD(d) {
        const char *other = fallback(sym);
        if ((!is_sym(d->sym, sym) && !(other && is_sym(d->sym, other))) ||
            !d->rhs != !rhs ||
            !(takes_struct(vm, d, lhs) || takes_struct(vm, d, rhs)))
            continue;
        list = list ? arena_format(vm, "%s, %s", describe(vm, d), list)
                    : describe(vm, d);
    }
    if (list)
        error_tok(vm, tok, "invalid operands to %s: '%s' and '%s'; there is %s",
                  sym, cc_type_spelling(vm, lhs->ty),
                  cc_type_spelling(vm, rhs->ty), list);
}

// An operand as the argument for its parameter. An _Atomic one is copied, since
// the function would read it without the atomic.
static Node *as_argument(VirtualMachine *vm, Node *n, bool by_addr,
                         Token *tok) {
    if (n->ty->is_atomic)
        n = new_cast(vm, n, unqualified(vm, n->ty));
    return by_addr ? addr_of_operand(vm, n, tok) : n;
}

static Node *call(VirtualMachine *vm, OverloadDef *d, Node *lhs, Node *rhs,
                  Token *tok) {
    // The host compiler picks the order of arguments, operands evaluate left to
    // right: `(tmp = lhs, f(tmp, rhs))`.
    bool  ordered = rhs && (node_has_side_effects(lhs) ||
                           node_has_side_effects(rhs));
    Node *set     = NULL;
    Node *a       = as_argument(vm, lhs, d->lhs_addr, tok);
    Node *b       = rhs ? as_argument(vm, rhs, d->rhs_addr, tok) : NULL;
    if (ordered) {
        add_type(vm, a);
        Type *ty = unqualified(vm, a->ty);
        if (ty->kind == TY_ARRAY)
            ty = pointer_to(vm, ty->base);
        Obj *tmp = new_lvar(vm, "", 0, ty);
        set = new_binary(vm, ND_ASSIGN, new_var_node(vm, tmp, tok), a, tok);
        a   = new_var_node(vm, tmp, tok);
    }
    a->next = b;
    if (b)
        b->next = NULL;
    Node *made = cc_new_operator_call(vm, d->fn, a, tok);
    if (!ordered)
        return made;
    Node *seq            = new_binary(vm, ND_COMMA, set, made, tok);
    seq->is_operator_seq = true;
    return seq;
}

static bool may_overload(VirtualMachine *vm, Node *lhs, Node *rhs) {
    if (!vm->compiler.has_overloads)
        return false;
    add_type(vm, lhs);
    if (rhs)
        add_type(vm, rhs);
    if (is_dependent(lhs->ty) || (rhs && is_dependent(rhs->ty)))
        return false;
    return is_struct_or_union(lhs->ty) || (rhs && is_struct_or_union(rhs->ty));
}

Node *cc_overloaded_binary(VirtualMachine *vm, const char *sym, Node *lhs,
                           Node *rhs, Token *tok) {
    if (!may_overload(vm, lhs, rhs))
        return NULL;
    const char *other = fallback(sym);
    for (int convert = 0; convert < 2; convert++) {
        OverloadDef *d = find(vm, sym, lhs, rhs, convert, tok);
        if (d)
            return call(vm, d, lhs, rhs, tok);
        if (!other || !(d = find(vm, other, lhs, rhs, convert, tok)))
            continue;
        Node *made = call(vm, d, lhs, rhs, tok);
        if (is_sym(sym, "!="))
            return new_unary(vm, ND_NOT, made, tok);
        return new_comparison(vm, sym, sym[1] ? ND_LE : ND_LT, *sym == '>',
                              made, new_num(vm, 0, tok), tok);
    }
    reject_operands(vm, sym, lhs, rhs, tok);
    return NULL;
}

Node *cc_overloaded_unary(VirtualMachine *vm, const char *sym, Node *operand,
                          Token *tok) {
    OverloadDef *d = may_overload(vm, operand, NULL)
                         ? find(vm, sym, operand, NULL, false, tok)
                         : NULL;
    return d ? call(vm, d, operand, NULL, tok) : NULL;
}

// `base[index]`: what the pointer from the "[]" function points to.
Node *cc_overloaded_subscript(VirtualMachine *vm, Node *base, Node *index,
                              Token *tok) {
    add_type(vm, base);
    if (!is_struct_or_union(base->ty))
        return NULL;
    Node *made = cc_overloaded_binary(vm, "[]", base, index, tok);
    return made ? new_unary(vm, ND_DEREF, made, tok) : NULL;
}

// Whether a comptime call among the operands may expand to one with a function,
// so the operator is built again then.
bool cc_overload_pending(VirtualMachine *vm, Node *lhs, Node *rhs) {
    if (!vm->compiler.has_overloads)
        return false;
    add_type(vm, lhs);
    if (rhs)
        add_type(vm, rhs);
    return is_dependent(lhs->ty) || (rhs && is_dependent(rhs->ty));
}
