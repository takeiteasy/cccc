#include "ccccl_lower.h"

#include <stdio.h>
#include <string.h>

static void ccccl_lower_error(CccclPlan *p, CccclForm *at, const char *what) {
    if (!p->has_error) {
        snprintf(p->error, sizeof(p->error), "%s", what);
        p->has_error = 1;
        p->error_pos = at ? at->pos : 0;
    }
}

/* Name mangling: lowercase, then '-' -> '_', '?' -> "_p", '!' -> "_bang",
 * '*' -> "_star", '/' -> "_slash", '>' -> "_gt", '<' -> "_lt", '=' -> "_eq",
 * else '_'; a leading digit gets a '_' prefix. */
static void ccccl_mangle(const char *lisp_name, char *out, int out_cap) {
    int         oi = 0;
    const char *s  = lisp_name;
    if (*s >= '0' && *s <= '9' && oi < out_cap - 1)
        out[oi++] = '_';
    for (; *s && oi < out_cap - 1; s++) {
        char c = *s;
        if (c >= 'A' && c <= 'Z') {
            out[oi++] = (char)(c - 'A' + 'a');
            continue;
        }
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            out[oi++] = c;
            continue;
        }
        switch (c) {
            case '-':
                out[oi++] = '_';
                break;
            case '?':
                if (oi < out_cap - 2) {
                    out[oi++] = '_';
                    out[oi++] = 'p';
                }
                break;
            case '!':
                if (oi < out_cap - 5) {
                    memcpy(out + oi, "_bang", 5);
                    oi += 5;
                }
                break;
            case '*':
                if (oi < out_cap - 5) {
                    memcpy(out + oi, "_star", 5);
                    oi += 5;
                }
                break;
            case '/':
                if (oi < out_cap - 6) {
                    memcpy(out + oi, "_slash", 6);
                    oi += 6;
                }
                break;
            case '>':
                if (oi < out_cap - 3) {
                    memcpy(out + oi, "_gt", 3);
                    oi += 3;
                }
                break;
            case '<':
                if (oi < out_cap - 3) {
                    memcpy(out + oi, "_lt", 3);
                    oi += 3;
                }
                break;
            case '=':
                if (oi < out_cap - 3) {
                    memcpy(out + oi, "_eq", 3);
                    oi += 3;
                }
                break;
            default:
                out[oi++] = '_';
                break;
        }
    }
    out[oi] = '\0';
}

static int ccccl_intern_sym(CccclPlan *p, CccclForm *at) {
    const char *name = at->atom;
    int i;
    for (i = 0; i < p->sym_count; i++)
        if (strcmp(p->syms[i].text, name) == 0)
            return i;
    if (p->sym_count >= CL_MAX_SYMS) {
        ccccl_lower_error(p, at, "symbol table exhausted");
        return 0;
    }
    {
        int idx = p->sym_count++;
        strncpy(p->syms[idx].text, name, sizeof(p->syms[idx].text) - 1);
        return idx;
    }
}

static int ccccl_find_fn(CccclPlan *p, const char *lisp_name) {
    int i;
    for (i = 0; i < p->fn_count; i++)
        if (!p->fns[i].is_lambda &&
            strcmp(p->fns[i].lisp_name, lisp_name) == 0)
            return i;
    return -1;
}

static CccclPlanFn *ccccl_new_fn(CccclPlan *p, CccclForm *at,
                                 const char *lisp_name, int is_lambda) {
    CccclPlanFn *fn;
    if (p->fn_count >= CL_MAX_FNS) {
        ccccl_lower_error(p, at, "function table exhausted");
        return &p->fns[0];
    }
    fn                     = &p->fns[p->fn_count++];
    fn->binding_count      = 0;
    fn->param_count        = 0;
    fn->self_label_binding = -1;
    fn->body               = -1;
    fn->is_lambda          = is_lambda;
    fn->needs_thunk        = 0;
    if (lisp_name) {
        strncpy(fn->lisp_name, lisp_name, sizeof(fn->lisp_name) - 1);
        ccccl_mangle(lisp_name, fn->c_name, (int)sizeof(fn->c_name));
    } else {
        static int gensym_n = 0;
        snprintf(fn->lisp_name, sizeof(fn->lisp_name), "<lambda>");
        snprintf(fn->c_name, sizeof(fn->c_name), "ccccl_lambda_%d", gensym_n++);
    }
    return fn;
}

/* Adds a binding to `fn`, deduping its C spelling against every binding
 * already in `fn` (an numeric suffix on collision) -- this project's
 * examples never shadow, so this is a safety net, not exercised. */
static int ccccl_add_binding(CccclPlanFn *fn, const char *lisp_name,
                             CccclBindKind kind) {
    CccclBinding *b;
    char          mangled[CL_NAME_LEN];
    int           i, suffix = 0;
    if (fn->binding_count >= CL_MAX_BINDINGS)
        return 0; /* caller's plan->has_error path already tripped elsewhere */
    ccccl_mangle(lisp_name, mangled, sizeof(mangled));
    b = &fn->bindings[fn->binding_count];
    strncpy(b->lisp_name, lisp_name, sizeof(b->lisp_name) - 1);
    strncpy(b->c_name, mangled, sizeof(b->c_name) - 1);
    for (;;) {
        int collide = 0;
        for (i = 0; i < fn->binding_count; i++)
            if (strcmp(fn->bindings[i].c_name, b->c_name) == 0) {
                collide = 1;
                break;
            }
        if (!collide)
            break;
        snprintf(b->c_name, sizeof(b->c_name), "%s_%d", mangled, ++suffix);
    }
    b->kind           = kind;
    b->capture_source = -1;
    return fn->binding_count++;
}

/* Lowering-time-only scope chain: one Scope per function currently being
 * lowered (nested for a LAMBDA/LABEL inside another function's body),
 * threaded through the recursion on the C call stack -- never stored in
 * CccclPlan. `active` is a stack of `fn`'s own binding indices currently
 * visible (params, pushed once; LET locals, pushed/popped around the
 * LET's own body). */
typedef struct Scope {
    CccclPlanFn  *fn;
    struct Scope *parent;
    int           active[CL_MAX_BINDINGS];
    int           active_len;
} Scope;

/* Resolves `name` against `sc`'s own active bindings, most-recently-pushed
 * first (so LET shadowing works); on a miss, recurses into the enclosing
 * scope and, if found there, adds a new BIND_CAPTURE binding to `sc->fn`
 * (memoized by name) recording which of the *parent's* own bindings to
 * read at the closure's creation site. This is what makes an arbitrarily
 * (lexically) nested LAMBDA capture a grandparent's variable: each
 * intermediate scope gets its own capture binding, transitively, purely as
 * a side effect of this recursion. */
static int resolve_symbol(CccclPlan *p, Scope *sc, const char *name) {
    int i;
    for (i = sc->active_len - 1; i >= 0; i--) {
        int bidx = sc->active[i];
        if (strcmp(sc->fn->bindings[bidx].lisp_name, name) == 0)
            return bidx;
    }
    if (!sc->parent)
        return -1;
    {
        int parent_bidx = resolve_symbol(p, sc->parent, name);
        if (parent_bidx < 0)
            return -1;
        for (i = 0; i < sc->fn->binding_count; i++)
            if (sc->fn->bindings[i].kind == BIND_CAPTURE &&
                strcmp(sc->fn->bindings[i].lisp_name, name) == 0)
                return i;
        {
            int idx = ccccl_add_binding(sc->fn, name, BIND_CAPTURE);
            sc->fn->bindings[idx].capture_source = parent_bidx;
            return idx;
        }
    }
}

static int ccccl_new_expr(CccclPlan *p, CccclExprKind kind) {
    CccclExpr *e;
    if (p->expr_count >= CL_MAX_EXPRS) {
        ccccl_lower_error(p, NULL, "expression arena exhausted");
        return 0;
    }
    e       = &p->exprs[p->expr_count];
    e->kind = kind;
    e->ival = 0;
    e->a = e->b = e->c = 0;
    e->child_count     = 0;
    e->let_count       = 0;
    e->is_self_tail    = 0;
    return p->expr_count++;
}

static int ccccl_lower_expr(CccclPlan *p, Scope *sc, CccclForm *e, int is_tail);

/* (quote FORM): FORM must be an atom, a number, or a list of these --
 * a nested list desugars recursively to CONS-of-QUOTE, so `(quote (a b))`
 * needs no dedicated runtime representation at all, only CK_CONS/
 * CK_QUOTE_ATOM the ordinary emitter already knows. Numbers and NIL/T are
 * self-evaluating -- quoting one is the identity. */
static int ccccl_lower_quote(CccclPlan *p, CccclForm *form) {
    if (form->kind == CL_FORM_INT) {
        int idx            = ccccl_new_expr(p, CK_INT);
        p->exprs[idx].ival = form->ival;
        return idx;
    }
    if (form->kind == CL_FORM_ATOM) {
        if (strcmp(form->atom, "NIL") == 0)
            return ccccl_new_expr(p, CK_NIL);
        if (strcmp(form->atom, "T") == 0)
            return ccccl_new_expr(p, CK_T);
        {
            int idx         = ccccl_new_expr(p, CK_QUOTE_ATOM);
            p->exprs[idx].a = ccccl_intern_sym(p, form);
            return idx;
        }
    }
    /* PAIR */
    {
        int car_e       = ccccl_lower_quote(p, form->car);
        int cdr_e       = ccccl_lower_quote(p, form->cdr);
        int idx         = ccccl_new_expr(p, CK_CONS);
        p->exprs[idx].a = car_e;
        p->exprs[idx].b = cdr_e;
        return idx;
    }
}

static int ccccl_form_is_atom(CccclForm *f, const char *text) {
    return f->kind == CL_FORM_ATOM && strcmp(f->atom, text) == 0;
}

/* A name a binding can introduce: not NIL, T or the reader's dot. */
static int ccccl_form_is_symbol(CccclForm *f) {
    return f->kind == CL_FORM_ATOM && strcmp(f->atom, "NIL") != 0 &&
           strcmp(f->atom, "T") != 0 && strcmp(f->atom, ".") != 0;
}

/* Where to report `f`: the reader shares one position-less `()`, so it is
 * reported at the enclosing form instead. */
static CccclForm *ccccl_site(CccclForm *f, CccclForm *enclosing) {
    return f->pos == 0 && ccccl_form_is_atom(f, "NIL") ? enclosing : f;
}

/* Elements in a proper list, or -1 for a dotted tail. */
static int ccccl_list_len(CccclForm *f) {
    int n = 0;
    for (; f && f->kind == CL_FORM_PAIR; f = f->cdr)
        n++;
    return !f || ccccl_form_is_atom(f, "NIL") ? n : -1;
}

static int ccccl_check_args(CccclPlan *p, CccclForm *e, CccclForm *rest, int n,
                            const char *name) {
    char buf[64];
    if (ccccl_list_len(rest) == n)
        return 1;
    snprintf(buf, sizeof(buf), "%s takes %d argument%s", name, n,
             n == 1 ? "" : "s");
    ccccl_lower_error(p, e, buf);
    return 0;
}

int ccccl_form_is_define(CccclForm *form) {
    return form->kind == CL_FORM_PAIR &&
           ccccl_form_is_atom(form->car, "DEFINE");
}

/* Lowers a LAMBDA/LABEL's params and body into `fn`, linked into the scope
 * chain via `parent`. `label_name`, if non-NULL, also binds that name to the
 * closure inside its own body. */
static void ccccl_lower_fn_body(CccclPlan *p, CccclPlanFn *fn, Scope *parent,
                                CccclForm *params, CccclForm *body,
                                const char *label_name) {
    Scope sc;
    sc.fn         = fn;
    sc.parent     = parent;
    sc.active_len = 0;

    {
        CccclForm *cur = params;
        if (ccccl_list_len(params) < 0) {
            ccccl_lower_error(p, params, "parameters must be a list");
            return;
        }
        for (; cur->kind == CL_FORM_PAIR; cur = cur->cdr)
            if (!ccccl_form_is_symbol(cur->car)) {
                ccccl_lower_error(p, ccccl_site(cur->car, cur),
                                  "parameter must be a symbol");
                return;
            }
        cur = params;
        while (cur->kind == CL_FORM_PAIR) {
            int idx = ccccl_add_binding(fn, cur->car->atom, BIND_PARAM);
            sc.active[sc.active_len++] = idx;
            fn->param_count++;
            cur = cur->cdr;
        }
    }
    if (label_name) {
        fn->self_label_binding =
            ccccl_add_binding(fn, label_name, BIND_CAPTURE);
        sc.active[sc.active_len++] = fn->self_label_binding;
    }
    fn->body = ccccl_lower_expr(p, &sc, body, 1);
}

static int ccccl_lower_args(CccclPlan *p, Scope *sc, CccclForm *args,
                            int *out_children) {
    int        n   = 0;
    CccclForm *cur = args;
    while (cur->kind == CL_FORM_PAIR) {
        if (n >= CL_MAX_CHILDREN) {
            ccccl_lower_error(p, cur, "too many arguments");
            return n;
        }
        out_children[n++] = ccccl_lower_expr(p, sc, cur->car, 0);
        cur               = cur->cdr;
    }
    return n;
}

/* out.a/b/c set for CK_CAR/CDR/ATOM/EQ/CONS/arith/IF; returns the new expr
 * index, or -1 if `kind` isn't one of the fixed-arity forms this covers. */
static int ccccl_lower_expr(CccclPlan *p, Scope *sc, CccclForm *e,
                            int is_tail) {
    if (p->has_error)
        return 0;

    if (e->kind == CL_FORM_INT) {
        int idx            = ccccl_new_expr(p, CK_INT);
        p->exprs[idx].ival = e->ival;
        return idx;
    }

    if (e->kind == CL_FORM_ATOM) {
        if (strcmp(e->atom, "NIL") == 0)
            return ccccl_new_expr(p, CK_NIL);
        if (strcmp(e->atom, "T") == 0)
            return ccccl_new_expr(p, CK_T);
        {
            int bidx = resolve_symbol(p, sc, e->atom);
            if (bidx >= 0) {
                int idx         = ccccl_new_expr(p, CK_VAR);
                p->exprs[idx].a = bidx;
                return idx;
            }
        }
        {
            int fi = ccccl_find_fn(p, e->atom);
            if (fi >= 0) {
                p->fns[fi].needs_thunk = 1;
                {
                    int idx         = ccccl_new_expr(p, CK_FN_VALUE);
                    p->exprs[idx].a = fi;
                    return idx;
                }
            }
        }
        {
            char buf[128];
            snprintf(buf, sizeof(buf), "unbound variable: %s", e->atom);
            ccccl_lower_error(p, e, buf);
        }
        return 0;
    }

    /* e is a PAIR: (head ...rest) */
    {
        CccclForm *head = e->car;
        CccclForm *rest = e->cdr;

        if (head->kind != CL_FORM_ATOM)
            goto application;

#define UNARY(NAME, KIND)                                                      \
    if (strcmp(head->atom, NAME) == 0) {                                       \
        int idx;                                                               \
        if (!ccccl_check_args(p, e, rest, 1, NAME))                            \
            return 0;                                                          \
        idx             = ccccl_new_expr(p, KIND);                             \
        p->exprs[idx].a = ccccl_lower_expr(p, sc, rest->car, 0);               \
        return idx;                                                            \
    }
#define BINARY(NAME, KIND)                                                     \
    if (strcmp(head->atom, NAME) == 0) {                                       \
        int a, b, idx;                                                         \
        if (!ccccl_check_args(p, e, rest, 2, NAME))                            \
            return 0;                                                          \
        a               = ccccl_lower_expr(p, sc, rest->car, 0);               \
        b               = ccccl_lower_expr(p, sc, rest->cdr->car, 0);          \
        idx             = ccccl_new_expr(p, KIND);                             \
        p->exprs[idx].a = a;                                                   \
        p->exprs[idx].b = b;                                                   \
        return idx;                                                            \
    }

        if (strcmp(head->atom, "QUOTE") == 0) {
            if (!ccccl_check_args(p, e, rest, 1, "QUOTE"))
                return 0;
            return ccccl_lower_quote(p, rest->car);
        }

        UNARY("CAR", CK_CAR)
        UNARY("CDR", CK_CDR)
        UNARY("ATOM", CK_ATOM)
        UNARY("PRINT", CK_PRINT)
        BINARY("EQ", CK_EQ)
        BINARY("CONS", CK_CONS)
        BINARY("+", CK_ADD)
        BINARY("-", CK_SUB)
        BINARY("*", CK_MUL)
        BINARY("/", CK_DIV)
        BINARY("MOD", CK_MOD)
        BINARY("<", CK_LT)
        BINARY("=", CK_NUMEQ)
#undef UNARY
#undef BINARY

        if (strcmp(head->atom, "IF") == 0) {
            int idx;
            int cond_e, then_e, else_e;
            if (!ccccl_check_args(p, e, rest, 3, "IF"))
                return 0;
            idx    = ccccl_new_expr(p, CK_IF);
            cond_e = ccccl_lower_expr(p, sc, rest->car, 0);
            then_e = ccccl_lower_expr(p, sc, rest->cdr->car, is_tail);
            else_e = ccccl_lower_expr(p, sc, rest->cdr->cdr->car, is_tail);
            p->exprs[idx].a = cond_e;
            p->exprs[idx].b = then_e;
            p->exprs[idx].c = else_e;
            return idx;
        }

        if (strcmp(head->atom, "COND") == 0) {
            int        idx    = ccccl_new_expr(p, CK_COND);
            CccclForm *clause = rest;
            int        n      = 0;
            while (clause->kind == CL_FORM_PAIR) {
                CccclForm *pair = clause->car;
                int        pred_e, val_e;
                if (ccccl_list_len(pair) != 2) {
                    ccccl_lower_error(p, ccccl_site(pair, clause),
                                      "COND clause must be (test value)");
                    return idx;
                }
                if (n + 2 > CL_MAX_CHILDREN) {
                    ccccl_lower_error(p, clause, "too many COND clauses");
                    return idx;
                }
                pred_e = ccccl_lower_expr(p, sc, pair->car, 0);
                val_e  = ccccl_lower_expr(p, sc, pair->cdr->car, is_tail);
                p->exprs[idx].children[n++] = pred_e;
                p->exprs[idx].children[n++] = val_e;
                clause                      = clause->cdr;
            }
            p->exprs[idx].child_count = n;
            return idx;
        }

        if (strcmp(head->atom, "LET") == 0) {
            CccclForm *bindings;
            CccclForm *body;
            int        idx;
            Scope      inner;
            int        n = 0;
            if (!ccccl_check_args(p, e, rest, 2, "LET"))
                return 0;
            bindings = rest->car;
            body     = rest->cdr->car;
            if (ccccl_list_len(bindings) < 0 ||
                (bindings->kind != CL_FORM_PAIR &&
                 !ccccl_form_is_atom(bindings, "NIL"))) {
                ccccl_lower_error(p, bindings,
                                  "LET takes a list of (name init) bindings");
                return 0;
            }
            idx      = ccccl_new_expr(p, CK_LET);
            inner.fn         = sc->fn;
            inner.parent     = sc->parent;
            inner.active_len = sc->active_len;
            memcpy(inner.active, sc->active, sizeof(int) * sc->active_len);

            {
                CccclForm *cur = bindings;
                while (cur->kind == CL_FORM_PAIR) {
                    CccclForm *b = cur->car; /* (name init) */
                    int        init_e;
                    int        bidx;
                    if (ccccl_list_len(b) != 2 || !ccccl_form_is_symbol(b->car)) {
                        ccccl_lower_error(p, ccccl_site(b, cur),
                                          "LET binding must be (name init)");
                        return idx;
                    }
                    if (n >= CL_MAX_CHILDREN) {
                        ccccl_lower_error(p, cur, "too many LET bindings");
                        return idx;
                    }
                    init_e = ccccl_lower_expr(p, sc, b->cdr->car, 0);
                    bidx = ccccl_add_binding(sc->fn, b->car->atom, BIND_LOCAL);
                    p->exprs[idx].children[n]     = init_e;
                    p->exprs[idx].let_bindings[n] = bidx;
                    n++;
                    inner.active[inner.active_len++] = bidx;
                    cur                              = cur->cdr;
                }
            }
            p->exprs[idx].child_count = n;
            p->exprs[idx].let_count   = n;
            p->exprs[idx].a = ccccl_lower_expr(p, &inner, body, is_tail);
            return idx;
        }

        if (strcmp(head->atom, "PROGN") == 0) {
            int        idx = ccccl_new_expr(p, CK_PROGN);
            CccclForm *cur = rest;
            int        n   = 0;
            while (cur->kind == CL_FORM_PAIR) {
                if (n >= CL_MAX_CHILDREN) {
                    ccccl_lower_error(p, cur, "too many PROGN forms");
                    return idx;
                }
                p->exprs[idx].children[n++] = ccccl_lower_expr(
                    p, sc, cur->car, is_tail && cur->cdr->kind != CL_FORM_PAIR);
                cur = cur->cdr;
            }
            p->exprs[idx].child_count = n;
            return idx;
        }

        if (strcmp(head->atom, "LAMBDA") == 0) {
            CccclForm   *params;
            CccclForm   *body;
            CccclPlanFn *lam;
            int          lam_fi;
            if (!ccccl_check_args(p, e, rest, 2, "LAMBDA"))
                return 0;
            params = rest->car;
            body   = rest->cdr->car;
            lam    = ccccl_new_fn(p, e, NULL, 1);
            lam_fi = (int)(lam - p->fns);
            ccccl_lower_fn_body(p, lam, sc, params, body, NULL);
            {
                int idx         = ccccl_new_expr(p, CK_LAMBDA);
                p->exprs[idx].a = lam_fi;
                return idx;
            }
        }
        if (strcmp(head->atom, "LABEL") == 0) {
            const char  *label_name;
            CccclForm   *lambda_form;
            CccclForm   *params;
            CccclForm   *body;
            CccclPlanFn *lam;
            int          lam_fi;
            if (!ccccl_check_args(p, e, rest, 2, "LABEL"))
                return 0;
            if (!ccccl_form_is_symbol(rest->car)) {
                ccccl_lower_error(p, ccccl_site(rest->car, e),
                                  "LABEL name must be a symbol");
                return 0;
            }
            lambda_form = rest->cdr->car; /* (LAMBDA (params) body) */
            if (lambda_form->kind != CL_FORM_PAIR ||
                !ccccl_form_is_atom(lambda_form->car, "LAMBDA") ||
                ccccl_list_len(lambda_form) != 3) {
                ccccl_lower_error(p, ccccl_site(lambda_form, e),
                                  "LABEL takes (LAMBDA (params) body)");
                return 0;
            }
            label_name = rest->car->atom;
            params     = lambda_form->cdr->car;
            body       = lambda_form->cdr->cdr->car;
            lam        = ccccl_new_fn(p, e, NULL, 1);
            lam_fi     = (int)(lam - p->fns);
            ccccl_lower_fn_body(p, lam, sc, params, body, label_name);
            {
                int idx         = ccccl_new_expr(p, CK_LAMBDA);
                p->exprs[idx].a = lam_fi;
                return idx;
            }
        }

    application:
        /* Application: (f a...) */
        if (head->kind == CL_FORM_ATOM) {
            int fi = ccccl_find_fn(p, head->atom);
            if (fi >= 0) {
                int idx         = ccccl_new_expr(p, CK_CALL_DIRECT);
                p->exprs[idx].a = fi;
                p->exprs[idx].child_count =
                    ccccl_lower_args(p, sc, rest, p->exprs[idx].children);
                p->exprs[idx].is_self_tail =
                    is_tail && fi == (int)(sc->fn - p->fns);
                return idx;
            }
        }
        /* (e a...) where e is itself an expression (e.g. a param bound to a
         * closure, or an inline LAMBDA) -- generic apply. */
        {
            int idx         = ccccl_new_expr(p, CK_APPLY);
            p->exprs[idx].a = ccccl_lower_expr(p, sc, head, 0);
            p->exprs[idx].child_count =
                ccccl_lower_args(p, sc, rest, p->exprs[idx].children);
            return idx;
        }
    }
}

/* Lowering the bodies separately lets a define call a later one, mutual
 * recursion included. */
CccclPlanFn *ccccl_declare_toplevel(CccclPlan *p, CccclForm *form) {
    if (p->has_error)
        return NULL;
    if (!ccccl_form_is_define(form))
        return NULL;
    {
        CccclForm *sig  = form->cdr->kind == CL_FORM_PAIR ? form->cdr->car : 0;
        CccclForm *rest = form->cdr->kind == CL_FORM_PAIR ? form->cdr->cdr : 0;
        if (!sig || sig->kind != CL_FORM_PAIR ||
            sig->car->kind != CL_FORM_ATOM || !rest ||
            ccccl_list_len(rest) != 1) {
            ccccl_lower_error(
                p, form, "expected (define (name params...) body) at toplevel");
            return NULL;
        }
        {
            const char *name = sig->car->atom;
            if (ccccl_find_fn(p, name) >= 0) {
                ccccl_lower_error(p, form, "duplicate toplevel define");
                return NULL;
            }
            return ccccl_new_fn(p, form, name, 0);
        }
    }
}

void ccccl_lower_toplevel_body(CccclPlan *p, CccclForm *form, CccclPlanFn *fn) {
    if (p->has_error || !fn)
        return;
    {
        CccclForm *sig    = form->cdr->car; /* (name params...) */
        CccclForm *body   = form->cdr->cdr->car;
        CccclForm *params = sig->cdr;
        ccccl_lower_fn_body(p, fn, NULL, params, body, NULL);
    }
}

