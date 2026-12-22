/*
 CCCC: Comprehensiev C Compensation Compiler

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

// Checks on pointers stored into variables and members. Part of <cccc/checked.h>.

#ifndef __CCCC_CHECKED_STORES_H
#define __CCCC_CHECKED_STORES_H

#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <cccc/reflection.h>

// ---- Stores ----------------------------------------------------------------

// The checked declaration a write to `lvalue` must satisfy.
[[cccc::comptime]] struct CcDecl cc_stored(struct CcFn *f, Node *lvalue) {
    struct CcDecl d    = {0, 0};
    int           kind = NodeKind(lvalue);
    // A dereference is one of the pointers in an array.
    if (kind == NK_VAR || kind == NK_MEMBER ||
        (kind == NK_DEREF && TypeKind(NodeType(lvalue)) == TK_PTR))
        d = cc_decl_of(f->fn, lvalue);
    if (!cc_ranged(d) || cc_is_array(d.type))
        d.type = 0;
    return d;
}

[[cccc::comptime]] bool cc_is_store(struct CcFn *f, Node *n) {
    bool nt = false;
    return NodeKind(n) == NK_ASSIGN && !cc_steps(n) &&
           cc_stored(f, NodeLhs(n)).type && cc_roots(f, NodeRhs(n), &nt);
}

// Collects the variables and sibling members a bounds argument names.
[[cccc::comptime]] void cc_names(struct CcFn *f, struct CcRun *run, Node *n) {
    Obj *var    = 0;
    int  param  = NodeParamIndex(n);
    int  unused;
    if (param >= 0) {
        Node *lvalue = NodeLhs(run->store);
        Obj  *owner  = NodeKind(lvalue) == NK_VAR
                           ? cc_param_owner(f->fn, NodeVarObj(lvalue), &unused)
                           : 0;
        if (owner)
            var = FnParamAt(owner, param);
    } else if (NodeSiblingName(n)) {
        if (run->nmembers < 8)
            run->members[run->nmembers++] = NodeSiblingName(n);
        return;
    } else if (NodeKind(n) == NK_VAR) {
        var = NodeVarObj(n);
    }
    if (var && run->nvars < 8)
        run->vars[run->nvars++] = var;
    int count = NodeChildCount(n);
    for (int i = 0; i < count; i++)
        cc_names(f, run, NodeChildAt(n, i));
}

[[cccc::comptime]] struct CcRun *cc_open_run(struct CcFn *f, Node *store,
                                             Node *anchor) {
    struct CcRun *run = &f->run[f->nrun++];
    *run              = (struct CcRun){store, anchor};
    bool  nt          = false;
    int   from        = cc_roots(f, NodeRhs(store), &nt);
    Node *inner       = cc_chained(f, NodeRhs(store));
    run->alloc        = inner && cc_run_of(f, inner)
                            ? cc_run_of(f, inner)->alloc
                            : (from & CCR_ALLOC) != 0;
    struct CcDecl d   = cc_stored(f, NodeLhs(store));
    run->d            = d;
    Node *lvalue      = NodeLhs(store);
    if (NodeKind(lvalue) == NK_DEREF) {
        Node *from = cc_root(NodeLhs(lvalue));
        if (NodeKind(from) == NK_MEMBER)
            run->object = NodeLhs(from);
    }
    if (cc_has(d, "count"))
        cc_names(f, run, cc_arg(d, "count", 0));
    else if (cc_has(d, "byte_count"))
        cc_names(f, run, cc_arg(d, "byte_count", 0));
    else if (cc_has(d, "bounds")) {
        cc_names(f, run, cc_arg(d, "bounds", 0));
        cc_names(f, run, cc_arg(d, "bounds", 1));
    }
    return run;
}

// `*tmp` is what an update such as `s->n++` took the address of.
[[cccc::comptime]] Node *cc_unalias(struct CcFn *f, Node *n) {
    if (NodeKind(n) == NK_DEREF) {
        Node *at = cc_uncast(NodeLhs(n));
        if (NodeKind(at) == NK_VAR && NodeVarObj(at) == f->alias)
            return f->alias_of;
    }
    return n;
}

// The struct the stored pointer is in, or in an array of.
[[cccc::comptime]] Node *cc_store_object(struct CcRun *run) {
    Node *stored = NodeLhs(run->store);
    return NodeKind(stored) == NK_MEMBER ? NodeLhs(stored) : run->object;
}

// Whether the run's check reads `lvalue`, as `store` would be rewritten by it.
[[cccc::comptime]] bool cc_names_write(struct CcRun *run, Node *lvalue,
                                       Node *object) {
    if (NodeKind(lvalue) == NK_VAR) {
        for (int i = 0; i < run->nvars; i++)
            if (run->vars[i] == NodeVarObj(lvalue))
                return true;
        return false;
    }
    Node *held = cc_store_object(run);
    if (NodeKind(lvalue) != NK_MEMBER || !held || !cc_same(object, held))
        return false;
    for (int i = 0; i < run->nmembers; i++)
        if (!strcmp(run->members[i], MemberName(NodeMember(lvalue))))
            return true;
    return false;
}

// Whether `lvalue` is read in working out `n`.
[[cccc::comptime]] bool cc_mentions(Node *n, Node *lvalue) {
    if (cc_same(n, lvalue))
        return true;
    int count = NodeChildCount(n);
    for (int i = 0; i < count; i++)
        if (cc_mentions(NodeChildAt(n, i), lvalue))
            return true;
    return false;
}

// Whether two stores' bounds name something in common.
[[cccc::comptime]] bool cc_shares(struct CcRun *a, struct CcRun *b) {
    Node *x = NodeLhs(a->store), *y = NodeLhs(b->store);
    if (cc_same(x, y))
        return false;
    for (int i = 0; i < a->nvars; i++)
        for (int j = 0; j < b->nvars; j++)
            if (a->vars[i] == b->vars[j])
                return true;
    Node *in = cc_store_object(a), *other = cc_store_object(b);
    if (!in || !other || !cc_same(in, other))
        return false;
    for (int i = 0; i < a->nmembers; i++)
        for (int j = 0; j < b->nmembers; j++)
            if (!strcmp(a->members[i], b->members[j]))
                return true;
    return false;
}

[[cccc::comptime]] void cc_close_runs(struct CcFn *f) {
    for (int i = 0; i < f->nrun; i++)
        f->run[i].open = false;
}

// One write in a sequence: it joins the open runs that read it, ends those
// whose pointer it replaces or moves, and may start one.
[[cccc::comptime]] void cc_write(struct CcFn *f, Node *assign) {
    Node *lvalue = cc_unalias(f, NodeLhs(assign));
    Node *object = NodeKind(lvalue) == NK_MEMBER
                       ? cc_unalias(f, NodeLhs(lvalue))
                       : 0;
    struct CcRun *own = 0;
    if (!cc_run_of(f, assign) && cc_is_store(f, assign))
        own = cc_open_run(f, assign, assign);
    for (int i = 0; i < f->nrun; i++) {
        struct CcRun *run = &f->run[i];
        if (!run->open || run == own)
            continue;
        Node *stored = NodeLhs(run->store);
        if (cc_same(lvalue, stored))
            run->open = false;
        else if (cc_names_write(run, lvalue, object) ||
                 (own && cc_shares(run, own)))
            run->anchor = assign;
        else if (cc_store_object(run) &&
                 cc_mentions(cc_store_object(run), lvalue))
            run->open = false;
    }
    if (own)
        own->open = true;
}

// Walks the expressions of consecutive statements in the order they run.
[[cccc::comptime]] void cc_feed(struct CcFn *f, Node *n) {
    int kind = NodeKind(n);
    if (kind == NK_CAST) {
        cc_feed(f, NodeLhs(n));
    } else if ((kind == NK_ADD || kind == NK_SUB) &&
               NodeKind(cc_uncast(NodeRhs(n))) == NK_NUM) {
        cc_feed(f, NodeLhs(n)); // `x++` is `(x += 1) - 1`
    } else if (kind == NK_COMMA) {
        cc_feed(f, NodeLhs(n));
        cc_feed(f, NodeRhs(n));
    } else if (kind == NK_ASSIGN) {
        Node *value = cc_uncast(NodeRhs(n));
        if (NodeKind(value) == NK_ADDR && NodeIsRmwAddress(value) &&
            NodeKind(NodeLhs(n)) == NK_VAR) {
            f->alias    = NodeVarObj(NodeLhs(n));
            f->alias_of = NodeLhs(value);
        } else {
            if (NodeKind(value) == NK_ASSIGN)
                cc_feed(f, value); // `a = b = c` writes `b` first
            cc_write(f, n);
        }
    } else if (kind != NK_NULL_EXPR && kind != NK_MEMZERO) {
        cc_close_runs(f);
    }
}

[[cccc::comptime]] void cc_sequence(struct CcFn *f, Node *block);

[[cccc::comptime]] void cc_statement(struct CcFn *f, Node *statement) {
    int kind = NodeKind(statement);
    if (kind == NK_BLOCK) {
        cc_sequence(f, statement);
    } else if (kind == NK_EXPR_STMT) {
        cc_feed(f, NodeLhs(statement));
    } else {
        cc_close_runs(f);
        // A labelled statement starts a sequence with what follows it.
        if (kind == NK_CASE || kind == NK_LABEL)
            cc_statement(f, NodeLhs(statement));
    }
}

[[cccc::comptime]] void cc_sequence(struct CcFn *f, Node *block) {
    int count = NodeChildCount(block);
    for (int i = 0; i < count; i++)
        cc_statement(f, NodeChildAt(block, i));
}

// An initializer: a comma chain that starts by zeroing what it fills.
[[cccc::comptime]] bool cc_is_init(Node *n) {
    return NodeKind(n) == NK_COMMA && NodeKind(NodeLhs(n)) == NK_MEMZERO;
}

// The stores of an initializer are checked once all of it has run.
[[cccc::comptime]] void cc_init_runs(struct CcFn *f, Node *n, Node *chain) {
    if (NodeKind(n) == NK_COMMA) {
        cc_init_runs(f, NodeLhs(n), chain);
        cc_init_runs(f, NodeRhs(n), chain);
    } else if (!cc_run_of(f, n) && cc_is_store(f, n)) {
        cc_open_run(f, n, chain);
    }
}

[[cccc::comptime]] void cc_plan_inits(struct CcFn *f, Node *n) {
    int count = NodeChildCount(n);
    for (int i = 0; i < count; i++)
        cc_plan_inits(f, NodeChildAt(n, i));
    if (cc_is_init(n))
        cc_init_runs(f, NodeRhs(n), n);
}

[[cccc::comptime]] void cc_plan_statements(struct CcFn *f, Node *n,
                                           bool inside) {
    int  kind = NodeKind(n);
    bool list = kind == NK_BLOCK || kind == NK_STMT_EXPR;
    if (list && !inside) {
        cc_close_runs(f);
        cc_sequence(f, n);
        cc_close_runs(f);
    }
    int count = NodeChildCount(n);
    for (int i = 0; i < count; i++)
        cc_plan_statements(f, NodeChildAt(n, i), list);
}

// The stores outside a statement list: a comma chain is still a sequence, and
// any other is checked where it happens.
[[cccc::comptime]] void cc_plan_rest(struct CcFn *f, Node *n) {
    if (NodeKind(n) == NK_COMMA) {
        cc_close_runs(f);
        cc_feed(f, n);
        cc_close_runs(f);
    }
    int count = NodeChildCount(n);
    for (int i = 0; i < count; i++)
        cc_plan_rest(f, NodeChildAt(n, i));
    if (!cc_run_of(f, n) && cc_is_store(f, n))
        cc_open_run(f, n, n);
}

[[cccc::comptime]] int cc_count_assigns(Node *n) {
    int total = NodeKind(n) == NK_ASSIGN;
    int count = NodeChildCount(n);
    for (int i = 0; i < count; i++)
        total += cc_count_assigns(NodeChildAt(n, i));
    return total;
}

[[cccc::comptime]] bool cc_is_nothing(Node *n) {
    if (NodeKind(n) == NK_COMMA)
        return cc_is_nothing(NodeLhs(n)) && cc_is_nothing(NodeRhs(n));
    return NodeKind(n) == NK_NULL_EXPR;
}

// `;` alone is no comma, so it sizes nothing.
[[cccc::comptime]] bool cc_sizes(Node *n) {
    return NodeKind(n) == NK_COMMA && cc_is_nothing(n);
}

// A declaration's initializer is compared like any other, allocator or not. It
// follows the statement that sizes a variable-length type, empty for the rest.
[[cccc::comptime]] void cc_plan_declarations(struct CcFn *f, Node *n) {
    int count = NodeChildCount(n);
    for (int i = 0; i < count; i++)
        cc_plan_declarations(f, NodeChildAt(n, i));
    if (NodeKind(n) != NK_BLOCK)
        return;
    bool sized = false;
    for (int i = 0; i < count; i++) {
        Node *statement = NodeChildAt(n, i);
        bool  plain     = NodeKind(statement) == NK_EXPR_STMT;
        Node *value     = plain ? NodeLhs(statement) : 0;
        if (sized && value && cc_run_of(f, value))
            cc_run_of(f, value)->alloc = false;
        sized = value && cc_sizes(value);
    }
}

// Takes the source's range with the stored value, and builds the check.
[[cccc::comptime]] void cc_store_checked(struct CcFn *f, struct CcRun *run) {
    Node *assign = run->store;
    Node *lvalue = NodeLhs(assign);
    Node *value  = NodeRhs(assign);
    Node *ahead  = 0, *before = 0, *lo = 0, *hi = 0, *end = 0;
    struct CcScope scope = {f->fn, 0, 0};
    int            position;
    if (NodeKind(lvalue) == NK_MEMBER) {
        cc_once(&ahead, NodeLhs(lvalue));
        scope.object = NodeLhs(lvalue);
    } else if (NodeKind(lvalue) == NK_DEREF) {
        // The slot's address is worked out once, for the store and the check.
        if (run->object) {
            cc_once(&ahead, run->object);
            scope.object = run->object;
        }
        if (cc_has_effects(NodeLhs(lvalue)))
            cc_hoist(&ahead, NodeLhs(lvalue));
    } else {
        Obj *owner = cc_param_owner(f->fn, NodeVarObj(lvalue), &position);
        if (owner)
            scope.fn = owner;
    }
    // What an allocator returned is often stored before the count it is for, with
    // a test for NULL between them. It is compared only when the count comes
    // with it, or does not change.
    // TODO(#396): a count written after the test is not compared.
    bool early = run->alloc && run->anchor == assign &&
                 (run->nvars || run->nmembers);
    struct CcCarry *local = cc_chained(f, value)
                                ? 0
                                : cc_carry_of(f, cc_root(value));
    struct CcRange  range;
    cc_source(f, value, &before, &range, false);
    // A local may also hold a checked pointer's range, which is compared here
    // all the same.
    if (early && local && (local->from & CCR_ACCESS)) {
        range.alo = 0;
        range.ahi = 0;
        early     = false;
    }
    cc_capture_range(&range, &before, &lo, &hi, &end);
    run->lo    = lo;
    run->hi    = hi;
    run->end   = end;
    Node *held = MakeLocalVarUnique(TypeUnqualified(NodeType(value)));
    before     = cc_then(before, MakeAssign(held, cc_move(value)));
    NodeSetRhs(assign, MakeCast(MakeComma(before, CopyNode(held)),
                                NodeType(value)));
    run->check = early ? 0
                       : cc_covers(run->d, &scope, held, lo, hi,
                                   end, false);
    Node *next = 0;
    if (run->anchor == assign && run->check) {
        next       = MakeComma(MakeComma(cc_move(assign), run->check),
                               CopyNode(lvalue));
        run->check = 0;
    }
    if (ahead)
        next = MakeComma(ahead, next ? next : cc_move(assign));
    if (next)
        ReplaceNode(assign, next);
}

// Runs the checks that were waiting for `n`.
[[cccc::comptime]] void cc_finish_runs(struct CcFn *f, Node *n) {
    Node *checks = 0;
    for (int i = 0; i < f->nrun; i++) {
        struct CcRun *run = &f->run[i];
        if (run->anchor != n || !run->check)
            continue;
        checks     = cc_then(checks, run->check);
        run->check = 0;
    }
    if (!checks)
        return;
    if (cc_is_init(n)) { // its value is not used
        ReplaceNode(n, MakeComma(cc_move(n), checks));
        return;
    }
    Node *held = MakeLocalVarUnique(TypeUnqualified(NodeType(n)));
    Node *next = MakeAssign(held, cc_move(n));
    ReplaceNode(n, MakeComma(MakeComma(next, checks), CopyNode(held)));
}

#endif // __CCCC_CHECKED_STORES_H
