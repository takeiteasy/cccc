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

// Which parts of a function body control can reach: -Wreturn-type and the
// `return 0` appended where the end can be reached, and -Wdiv-by-zero.

#include "./parse_internal.h"
#include "host.h"

// How a program point is reached. LIVE_UNNAMED: only when an enum holds a value
// that no enumerator names, by falling out of a `switch` that handles them all.
typedef enum { DEAD, LIVE_UNNAMED, LIVE } Live;

typedef struct {
    VirtualMachine *vm;
    // unique_label -> LabelState
    HashMap labels;
    Live    computed; // the `goto *p` seen so far
    Live    cases;    // what enters the labels of the current switch
    Node   *entry;    // the only label entered, for a constant condition
    bool    again;    // a label already passed became live
    bool    comptime; // a comptime call is still to be expanded
    bool    divides;  // a reachable division by zero
    bool    report;   // the last pass, which warns about them
    HashMap reported;
} Flow;

typedef struct {
    Live live;
    bool passed;
} LabelState;

static Live flow_expr(Flow *f, Node *node, Live live);
static Live flow_stmt(Flow *f, Node *node, Live live);

static Live either(Live a, Live b) {
    return a > b ? a : b;
}

static LabelState *label_state(Flow *f, const char *label) {
    long long   key = (long long)(intptr_t)label;
    LabelState *s   = hashmap_get_int(&f->labels, key);
    if (!s) {
        s = arena_alloc(&f->vm->compiler.parser_arena, sizeof *s);
        *s = (LabelState){0};
        hashmap_put_int(&f->labels, key, s);
    }
    return s;
}

static void jump(Flow *f, const char *label, Live live) {
    if (!label || live == DEAD)
        return;
    LabelState *s = label_state(f, label);
    if (live <= s->live)
        return;
    s->live = live;
    if (s->passed)
        f->again = true;
}

static Live arrive(Flow *f, const char *label, Live live) {
    if (!label)
        return live;
    LabelState *s = label_state(f, label);
    s->passed     = true;
    return either(live, s->live);
}

bool cc_call_is_noreturn(VirtualMachine *vm, Node *call) {
    if (call->func_ty && call->func_ty->is_noreturn)
        return true;
    Node *callee = call->lhs;
    while (callee && (callee->kind == ND_CAST || callee->kind == ND_DEREF ||
                      callee->kind == ND_ADDR))
        callee = callee->lhs;
    Obj *fn = callee && callee->kind == ND_VAR ? callee->var : NULL;
    return fn && fn->is_function &&
           (fn->is_noreturn || fn == vm->compiler.builtin_longjmp ||
            fn == vm->compiler.builtin__longjmp);
}

// Runs `fold` on a condition. What it cannot fold (`1/0`) is no error here, and
// gives -1.
static int64_t try_fold(VirtualMachine *vm, Node *node,
                        int64_t (*fold)(VirtualMachine *, Node *)) {
    jmp_buf      *saved_jmp     = vm->error_jmp_buf;
    bool          saved_collect = vm->collect_errors;
    char         *saved_message = vm->error_message;
    char         *saved_text    = vm->error_text;
    CompileError *saved_notes   = vm->pending_notes;
    jmp_buf       local;
    volatile int64_t value = -1;
    vm->error_jmp_buf      = &local;
    vm->collect_errors     = false;
    vm->error_recovers     = true;
    if (!setjmp(local))
        value = fold(vm, node);
    vm->error_recovers = false;
    vm->error_jmp_buf  = saved_jmp;
    vm->collect_errors = saved_collect;
    vm->error_message  = saved_message;
    vm->error_text     = saved_text;
    vm->pending_notes  = saved_notes;
    return value;
}

static int64_t fold_condition(VirtualMachine *vm, Node *cond) {
    return static_branch_value(vm, cond);
}

// 1 or 0 for a condition that never varies, else -1.
static int constant_condition(Flow *f, Node *cond) {
    return (int)try_fold(f->vm, cond, fold_condition);
}

static Live flow_list(Flow *f, Node *node, Live live) {
    for (; node; node = node->next)
        live = flow_stmt(f, node, live);
    return live;
}

static bool is_zero(VirtualMachine *vm, Node *node) {
    return node && is_const_expr(vm, node) && !eval_truthy(vm, node);
}

static void check_divisor(Flow *f, Node *div) {
    Type *ty = div->ty && div->ty->is_vector ? div->ty->base : div->ty;
    if (!ty || !is_integer(ty) || div->rhs->ty->is_vector ||
        !is_zero(f->vm, div->rhs))
        return;
    // The difference of two pointers to a type of size zero.
    Node *diff = div->lhs;
    while (diff->kind == ND_CAST)
        diff = diff->lhs;
    if (diff->kind == ND_SUB && diff->lhs->ty && diff->lhs->ty->base)
        return;
    f->divides = true;
    // A loop's condition is passed more than once.
    if (!f->report ||
        hashmap_get_int(&f->reported, (long long)(intptr_t)div))
        return;
    hashmap_put_int(&f->reported, (long long)(intptr_t)div, div);
    warn_tok(f->vm, div->tok, CCCC_WARN_DIV_BY_ZERO, "%s by zero",
             div->kind == ND_DIV || (div->kind == ND_VECTOR_OP &&
                                     div->val == ND_DIV)
                 ? "division"
                 : "remainder");
}

static Live flow_expr(Flow *f, Node *node, Live live) {
    if (!node)
        return live;
    cc_stack_check(f->vm, node->tok);
    switch (node->kind) {
        case ND_NUM:
        case ND_VAR:
        case ND_BLOCK_LITERAL:
            return live;
        case ND_UNREACHABLE:
            return DEAD;
        case ND_MACRO_CALL:
            f->comptime = true;
            return live;
        case ND_STMT_EXPR:
            return flow_list(f, node->body, live);
        case ND_LOGAND:
        case ND_LOGOR: {
            live       = flow_expr(f, node->lhs, live);
            int  on    = node->kind == ND_LOGAND;
            int  value = constant_condition(f, node->lhs);
            Live right = flow_expr(f, node->rhs, value == !on ? DEAD : live);
            return value == on ? right : live;
        }
        case ND_COND: {
            Node *cond = node_ctl(node)->cond;
            live       = flow_expr(f, cond, live);
            int  value = constant_condition(f, cond);
            Live yes   = flow_expr(f, node_ctl(node)->then,
                                   value == 0 ? DEAD : live);
            Live no    = flow_expr(f, node_ctl(node)->els,
                                   value == 1 ? DEAD : live);
            return either(yes, no);
        }
        case ND_FUNCALL:
        case ND_BLOCK_CALL:
            live = flow_expr(f, node->lhs, live);
            for (Node *arg = node->args; arg; arg = arg->next)
                live = flow_expr(f, arg, live);
            return cc_call_is_noreturn(f->vm, node) ? DEAD : live;
        case ND_DIV:
        case ND_MOD:
            live = flow_expr(f, node->lhs, live);
            live = flow_expr(f, node->rhs, live);
            if (live == LIVE)
                check_divisor(f, node);
            return live;
        case ND_VECTOR_OP:
            live = flow_expr(f, node->lhs, live);
            live = flow_expr(f, node->rhs, live);
            if (live == LIVE && (node->val == ND_DIV || node->val == ND_MOD))
                check_divisor(f, node);
            return live;
        default:
            live = flow_expr(f, node->lhs, live);
            return flow_expr(f, node->rhs, live);
    }
}

// What leaves a loop at its condition.
static Live flow_exit(Flow *f, Node *cond, Live live) {
    if (!cond)
        return DEAD;
    live = flow_expr(f, cond, live);
    return constant_condition(f, cond) == 1 ? DEAD : live;
}

static bool names_every_enumerator(Node *sw) {
    Type *ty = node_ctl(sw)->cond->ty;
    // Integer promotion wraps the enum in a cast.
    for (Node *n = node_ctl(sw)->cond; n && n->kind == ND_CAST; n = n->lhs)
        if (n->lhs && n->lhs->ty && n->lhs->ty->kind == TY_ENUM)
            ty = n->lhs->ty;
    if (!ty || ty->kind != TY_ENUM || !type_agg(ty)->enum_constants)
        return false;
    for (EnumConstant *ec = type_agg(ty)->enum_constants; ec; ec = ec->next) {
        Node *c = node_ctl(sw)->case_next;
        while (c && !(ec->value >= node_ctl(c)->begin &&
                      ec->value <= node_ctl(c)->end))
            c = node_ctl(c)->case_next;
        if (!c)
            return false;
    }
    return true;
}

// The address of the label a constant condition selects, 0 for none, or -1 when
// the condition varies.
static int64_t fold_switch(VirtualMachine *vm, Node *sw) {
    if (!is_const_expr(vm, node_ctl(sw)->cond))
        return -1;
    int64_t value = eval(vm, node_ctl(sw)->cond);
    Node   *label = node_ctl(sw)->default_case;
    for (Node *c = node_ctl(sw)->case_next; c; c = node_ctl(c)->case_next)
        if (value >= node_ctl(c)->begin && value <= node_ctl(c)->end)
            label = c;
    return (int64_t)(intptr_t)label;
}

static Live flow_switch(Flow *f, Node *node, Live live) {
    Live  saved_cases = f->cases;
    Node *saved_entry = f->entry, *entry = NULL;
    live              = flow_expr(f, node_ctl(node)->cond, live);
    int64_t label     = try_fold(f->vm, node, fold_switch);
    bool constant     = label != -1;
    if (constant)
        entry = (Node *)(intptr_t)label;
    f->cases          = constant && !entry ? DEAD : live;
    f->entry          = entry;
    Live end          = flow_stmt(f, node_ctl(node)->then, DEAD);
    f->cases          = saved_cases;
    f->entry          = saved_entry;
    if (constant ? !entry : !node_ctl(node)->default_case)
        end = either(end, live != DEAD && !constant && names_every_enumerator(node)
                              ? LIVE_UNNAMED
                              : live);
    return arrive(f, node_ctl(node)->brk_label, end);
}

static Live flow_stmt(Flow *f, Node *node, Live live) {
    if (!node)
        return live;
    switch (node->kind) {
        case ND_BLOCK:
            return flow_list(f, node->body, live);
        case ND_EXPR_STMT:
            return flow_expr(f, node->lhs, live);
        case ND_RETURN:
            flow_expr(f, node->lhs, live);
            return DEAD;
        case ND_IF: {
            Node *cond  = node_ctl(node)->cond;
            live        = flow_expr(f, cond, live);
            int  value  = constant_condition(f, cond);
            Live yes    = flow_stmt(f, node_ctl(node)->then,
                                    value == 0 ? DEAD : live);
            Live no     = flow_stmt(f, node_ctl(node)->els,
                                    value == 1 ? DEAD : live);
            return either(yes, no);
        }
        case ND_FOR: {
            Node *cond = node_ctl(node)->cond;
            live       = flow_stmt(f, node_ctl(node)->init, live);
            // The loop itself names its top, where the condition is tested.
            Live top   = arrive(f, (const char *)node, live);
            Live exit  = flow_exit(f, cond, top);
            bool never = cond && constant_condition(f, cond) == 0;
            Live end   = flow_stmt(f, node_ctl(node)->then,
                                   never ? DEAD : flow_expr(f, cond, top));
            end        = arrive(f, node_ctl(node)->cont_label, end);
            end        = flow_expr(f, node_ctl(node)->inc, end);
            jump(f, (const char *)node, end);
            return arrive(f, node_ctl(node)->brk_label, exit);
        }
        case ND_DO: {
            Node *cond = node_ctl(node)->cond;
            // The loop itself names its top.
            Live end = flow_stmt(f, node_ctl(node)->then,
                                 arrive(f, (const char *)node, live));
            end      = arrive(f, node_ctl(node)->cont_label, end);
            if (constant_condition(f, cond) != 0)
                jump(f, (const char *)node, flow_expr(f, cond, end));
            return arrive(f, node_ctl(node)->brk_label,
                          flow_exit(f, cond, end));
        }
        case ND_SWITCH:
            return flow_switch(f, node, live);
        case ND_CASE:
            if (!f->entry || f->entry == node)
                live = either(live, f->cases);
            return flow_stmt(f, node->lhs, live);
        case ND_GOTO:
            jump(f, node_ctl(node)->unique_label, live);
            return DEAD;
        case ND_GOTO_EXPR:
            live = flow_expr(f, node->lhs, live);
            if (live > f->computed) {
                f->computed = live;
                f->again    = true;
            }
            return DEAD;
        case ND_LABEL:
            live = arrive(f, node_ctl(node)->unique_label, live);
            if (node->label_used)
                live = either(live, f->computed);
            return flow_stmt(f, node->lhs, live);
        case ND_ASM:
            for (Node *g = node_asm(node)->asm_labels; g; g = g->next)
                jump(f, node_ctl(g)->unique_label, live);
            return live;
        default:
            return flow_expr(f, node, live);
    }
}

static Live flow_function(VirtualMachine *vm, Obj *fn, bool *comptime) {
    Flow f = {.vm = vm};
    Live end;
    do {
        f.again = false;
        end     = flow_stmt(&f, obj_fn(fn)->body, LIVE);
    } while (f.again);
    // An expansion can change what is reachable, so its walk reports.
    if (f.divides && !f.comptime) {
        f.report = true;
        flow_stmt(&f, obj_fn(fn)->body, LIVE);
        hashmap_deinit_borrowed(&f.reported);
    }
    hashmap_deinit_borrowed(&f.labels);
    *comptime = f.comptime;
    return end;
}

static void append_return_zero(VirtualMachine *vm, Obj *fn, Token *tok) {
    Type *ty  = fn->ty->return_ty;
    Node *ret = new_node(vm, ND_RETURN, tok);
    if (ty->kind == TY_STRUCT || ty->kind == TY_UNION || ty->is_vector) {
        Obj  *zero  = new_lvar(vm, "", 0, unqualified(vm, ty));
        Node *clear = new_node(vm, ND_MEMZERO, tok);
        clear->var  = zero;
        ret->lhs = new_binary(vm, ND_COMMA, clear, new_var_node(vm, zero, tok),
                              tok);
    } else {
        ret->lhs = new_cast(vm, new_num(vm, 0, tok), ty);
    }
    add_type(vm, ret);

    Node **cur = &obj_fn_mut(vm, fn)->body->body;
    while (*cur)
        cur = &(*cur)->next;
    *cur = ret;
}

void cc_check_function_end(VirtualMachine *vm, Obj *fn, Token *tok) {
    Type *ty = fn->ty->return_ty;
    bool comptime;
    Live end = flow_function(vm, fn, &comptime);
    // The call may expand to a `return`.
    if (comptime) {
        obj_fn_mut(vm, fn)->unchecked_end = tok;
        return;
    }
    if (end == DEAD ||
        (!fn->is_noreturn &&
         (ty->kind == TY_VOID || strcmp(fn->name, "main") == 0)))
        return;

    if (fn->is_noreturn) {
        if (end == LIVE)
            warn_tok(vm, tok, CCCC_WARN_RETURN_TYPE,
                     "function declared 'noreturn' can return");
        return;
    }
    if (end == LIVE)
        warn_tok(vm, tok, CCCC_WARN_RETURN_TYPE,
                 "control reaches end of non-void function");
    append_return_zero(vm, fn, tok);
}

void cc_check_expanded_function_end(VirtualMachine *vm, Obj *fn) {
    Token *tok = obj_fn(fn)->unchecked_end;
    if (!tok)
        return;
    obj_fn_mut(vm, fn)->unchecked_end = NULL;
    cc_check_function_end(vm, fn, tok);
}
