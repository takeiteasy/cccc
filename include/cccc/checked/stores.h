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
    if (NodeKind(n) != NK_ASSIGN || cc_steps(n))
        return false;
    struct CcDecl d = cc_stored(f, NodeLhs(n));
    return d.type && (cc_roots(f, NodeRhs(n), &nt) ||
                      (!cc_open_string(d) && cc_open_source(f, NodeRhs(n))));
}

// Whether `n`, part of the bounds `run` checks, names `var`, or with `var`
// null the sibling `member`, or with both null anything at all.
[[cccc::comptime]] bool cc_bounds_name(struct CcRun *run, Node *n, Obj *var,
                                       const char *member) {
    bool        any     = !var && !member;
    int         param   = NodeParamIndex(n);
    const char *sibling = NodeSiblingName(n);
    if (param >= 0)
        return run->owner && (any || FnParamAt(run->owner, param) == var);
    if (sibling)
        return any || (member && !strcmp(sibling, member));
    if (NodeKind(n) == NK_VAR && (any || NodeVarObj(n) == var))
        return true;
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        if (cc_bounds_name(run, kid[i], var, member))
            return true;
    return false;
}

[[cccc::comptime]] bool cc_run_names(struct CcRun *run, Obj *var,
                                     const char *member) {
    if (cc_has(run->d, "count"))
        return cc_bounds_name(run, cc_arg(run->d, "count", 0), var, member);
    if (cc_has(run->d, "byte_count"))
        return cc_bounds_name(run, cc_arg(run->d, "byte_count", 0), var,
                              member);
    return cc_has(run->d, "bounds") &&
           (cc_bounds_name(run, cc_arg(run->d, "bounds", 0), var, member) ||
            cc_bounds_name(run, cc_arg(run->d, "bounds", 1), var, member));
}

[[cccc::comptime]] struct CcRun *cc_open_run(struct CcFn *f, Node *store,
                                             Node *anchor) {
    struct CcRun *run = &f->run[f->nrun++];
    *run              = (struct CcRun){store, anchor};
    cc_map_add(&f->bystore, store, f->nrun);
    bool  nt          = false;
    int   from        = cc_roots(f, NodeRhs(store), &nt);
    Node *inner       = cc_chained(f, NodeRhs(store));
    run->alloc        = inner && cc_run_of(f, inner)
                            ? cc_run_of(f, inner)->alloc
                            : (from & CCR_ALLOC) != 0;
    run->d            = cc_stored(f, NodeLhs(store));
    Node *lvalue      = NodeLhs(store);
    int   unused;
    if (NodeKind(lvalue) == NK_VAR)
        run->owner = cc_param_owner(f->fn, NodeVarObj(lvalue), &unused);
    if (NodeKind(lvalue) == NK_DEREF) {
        Node *base = cc_root(NodeLhs(lvalue));
        if (NodeKind(base) == NK_MEMBER)
            run->object = cc_enclosing(NodeLhs(base));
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
    return NodeKind(stored) == NK_MEMBER ? cc_enclosing(NodeLhs(stored))
                                         : run->object;
}

// Whether the run's check reads `lvalue`, as `store` would be rewritten by it.
[[cccc::comptime]] bool cc_names_write(struct CcRun *run, Node *lvalue,
                                       Node *object) {
    if (NodeKind(lvalue) == NK_VAR)
        return cc_run_names(run, NodeVarObj(lvalue), 0);
    Node *held = cc_store_object(run);
    return NodeKind(lvalue) == NK_MEMBER && held && cc_same(object, held) &&
           cc_run_names(run, 0, MemberName(NodeMember(lvalue)));
}

// Whether `lvalue` is read in working out `n`.
[[cccc::comptime]] bool cc_mentions(Node *n, Node *lvalue) {
    if (cc_same(n, lvalue))
        return true;
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        if (cc_mentions(kid[i], lvalue))
            return true;
    return false;
}

// Whether something named in `n`, part of `a`'s bounds, is named by `b`'s.
// Members count only when both are in one struct.
[[cccc::comptime]] bool cc_shared_name(struct CcRun *a, struct CcRun *b,
                                       Node *n, bool siblings) {
    int         param   = NodeParamIndex(n);
    const char *sibling = NodeSiblingName(n);
    if (param >= 0)
        return a->owner && cc_run_names(b, FnParamAt(a->owner, param), 0);
    if (sibling)
        return siblings && cc_run_names(b, 0, sibling);
    if (NodeKind(n) == NK_VAR)
        return cc_run_names(b, NodeVarObj(n), 0);
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        if (cc_shared_name(a, b, kid[i], siblings))
            return true;
    return false;
}

// Whether two stores' bounds name something in common.
[[cccc::comptime]] bool cc_shares(struct CcRun *a, struct CcRun *b) {
    if (cc_same(NodeLhs(a->store), NodeLhs(b->store)))
        return false;
    Node *in = cc_store_object(a), *other = cc_store_object(b);
    bool  siblings = in && other && cc_same(in, other);
    if (cc_has(a->d, "count"))
        return cc_shared_name(a, b, cc_arg(a->d, "count", 0), siblings);
    if (cc_has(a->d, "byte_count"))
        return cc_shared_name(a, b, cc_arg(a->d, "byte_count", 0), siblings);
    return cc_has(a->d, "bounds") &&
           (cc_shared_name(a, b, cc_arg(a->d, "bounds", 0), siblings) ||
            cc_shared_name(a, b, cc_arg(a->d, "bounds", 1), siblings));
}

[[cccc::comptime]] void cc_close_runs(struct CcFn *f) {
    for (int i = 0; i < f->nlive; i++)
        f->run[f->live[i]].open = false;
    f->nlive = 0;
    f->nwide = 0;
}

[[cccc::comptime]] const void *cc_name_key(const char *name) {
    unsigned long hash = 14695981039346656037UL;
    while (*name)
        hash = (hash ^ (unsigned char)*name++) * 1099511628211UL;
    return (const void *)(hash | 1);
}

[[cccc::comptime]] void cc_add_key(struct CcRun *run, const void *key) {
    for (int i = 0; i < run->nkey; i++)
        if (run->key[i] == key)
            return;
    if (run->nkey == CC_KEYS)
        run->wide = true;
    else
        run->key[run->nkey++] = key;
}

// Files the names cc_bounds_name finds in `n`.
[[cccc::comptime]] void cc_key_names(struct CcRun *run, Node *n) {
    int         param   = NodeParamIndex(n);
    const char *sibling = NodeSiblingName(n);
    if (param >= 0) {
        if (run->owner)
            cc_add_key(run, FnParamAt(run->owner, param));
        return;
    }
    if (sibling) {
        cc_add_key(run, cc_name_key(sibling));
        return;
    }
    if (NodeKind(n) == NK_VAR)
        cc_add_key(run, NodeVarObj(n));
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        cc_key_names(run, kid[i]);
}

[[cccc::comptime]] void cc_key_parts(struct CcRun *run, Node *n) {
    cc_add_key(run, cc_key(n));
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        cc_key_parts(run, kid[i]);
}

// Files the run's own names, unless that was done.
[[cccc::comptime]] void cc_watch_names(struct CcRun *run) {
    if (run->nkey)
        return;
    const char *names[2] = {"count", "byte_count"};
    for (int i = 0; i < 2; i++)
        if (cc_has(run->d, names[i]))
            cc_key_names(run, cc_arg(run->d, names[i], 0));
    for (int i = 0; i < 2 && cc_has(run->d, "bounds"); i++)
        cc_key_names(run, cc_arg(run->d, "bounds", i));
    run->named = run->nkey;
}

// Lets later writes find the run.
[[cccc::comptime]] void cc_watch(struct CcFn *f, struct CcRun *run) {
    cc_watch_names(run);
    cc_add_key(run, cc_key(NodeLhs(run->store)));
    if (cc_store_object(run))
        cc_key_parts(run, cc_store_object(run));
    int at              = (int)(run - f->run);
    run->open           = true;
    f->live[f->nlive++] = at;
    if (run->wide) {
        f->wide[f->nwide++] = at;
        return;
    }
    for (int i = 0; i < run->nkey; i++) {
        int *head    = cc_map_at(&f->watch, run->key[i]);
        run->link[i] = *head;
        *head        = at * CC_KEYS + i + 1;
    }
}

// What the write of `lvalue` does to an open run.
[[cccc::comptime]] void cc_meet(struct CcRun *run, struct CcRun *own,
                                Node *assign, Node *lvalue, Node *object) {
    if (!run->open || run == own)
        return;
    if (cc_same(lvalue, NodeLhs(run->store)))
        run->open = false;
    else if (cc_names_write(run, lvalue, object) ||
             (own && cc_shares(run, own)))
        run->anchor = assign;
    else if (cc_store_object(run) &&
             cc_mentions(cc_store_object(run), lvalue))
        run->open = false;
}

// Meets the runs filed under `key`, dropping the ones since closed.
[[cccc::comptime]] void cc_meet_keyed(struct CcFn *f, const void *key,
                                      struct CcRun *own, Node *assign,
                                      Node *lvalue, Node *object) {
    int at = cc_map_find(&f->watch, key, cc_map_slot(&f->watch, key));
    for (int *link = at < 0 ? 0 : &f->watch.value[at]; link && *link;) {
        int           entry = *link - 1;
        struct CcRun *run   = &f->run[entry / CC_KEYS];
        cc_meet(run, own, assign, lvalue, object);
        if (run->open || run == own)
            link = &run->link[entry % CC_KEYS];
        else
            *link = run->link[entry % CC_KEYS];
    }
}

// One write in a sequence: it joins the open runs that read it, ends those
// whose pointer it replaces or moves, and may start one.
[[cccc::comptime]] void cc_write(struct CcFn *f, Node *assign) {
    Node *lvalue = cc_unalias(f, NodeLhs(assign));
    Node *object = NodeKind(lvalue) == NK_MEMBER
                       ? cc_enclosing(cc_unalias(f, NodeLhs(lvalue)))
                       : 0;
    struct CcRun *own = 0;
    if (!cc_run_of(f, assign) && cc_is_store(f, assign))
        own = cc_open_run(f, assign, assign);
    // A write to a struct member or variable reaches a run through the
    // expression, or through its name; another store, through its own names.
    if (f->nlive) {
        if (own) {
            cc_watch_names(own);
        }
        if (own && own->wide) {
            for (int i = 0; i < f->nlive; i++)
                cc_meet(&f->run[f->live[i]], own, assign, lvalue, object);
        } else {
            cc_meet_keyed(f, cc_key(lvalue), own, assign, lvalue, object);
            if (NodeKind(lvalue) == NK_VAR)
                cc_meet_keyed(f, NodeVarObj(lvalue), own, assign, lvalue,
                              object);
            if (NodeKind(lvalue) == NK_MEMBER)
                cc_meet_keyed(f,
                              cc_name_key(MemberName(NodeMember(lvalue))),
                              own, assign, lvalue, object);
            for (int i = 0; own && i < own->named; i++)
                cc_meet_keyed(f, own->key[i], own, assign, lvalue, object);
            for (int i = 0; i < f->nwide; i++)
                cc_meet(&f->run[f->wide[i]], own, assign, lvalue, object);
        }
    }
    // No later write can add to a check whose bounds name nothing.
    if (own && cc_run_names(own, 0, 0))
        cc_watch(f, own);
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

// Whether control never passes the end of `n`.
[[cccc::comptime]] bool cc_exits(Node *n) {
    int kind = NodeKind(n);
    if (kind == NK_RETURN || kind == NK_GOTO)
        return true;
    if (kind == NK_EXPR_STMT || kind == NK_CAST)
        return cc_exits(NodeLhs(n));
    if (kind == NK_BLOCK) {
        int count = NodeChildCount(n);
        return count && cc_exits(NodeChildAt(n, count - 1));
    }
    if (kind == NK_IF)
        return NodeElse(n) && cc_exits(NodeThen(n)) && cc_exits(NodeElse(n));
    if (kind != NK_FUNCALL || NodeKind(NodeLhs(n)) != NK_VAR)
        return false;
    const char *names[6] = {"exit",           "abort",
                            "_Exit",          "quick_exit",
                            "__builtin_trap", "__builtin_unreachable"};
    for (int i = 0; i < 6; i++)
        if (!strcmp(ObjName(NodeVarObj(NodeLhs(n))), names[i]))
            return true;
    return false;
}

[[cccc::comptime]] bool cc_is_zero(Node *n) {
    while (NodeKind(n) == NK_CAST)
        n = NodeLhs(n);
    long value = 0;
    return cc_constant(n, &value) && !value;
}

// The pointer `condition` is true for when null, as in `!p`, or NULL.
[[cccc::comptime]] Node *cc_tested_null(Node *condition) {
    while (NodeKind(condition) == NK_CAST)
        condition = NodeLhs(condition);
    Node *tested = 0;
    if (NodeKind(condition) == NK_NOT)
        tested = NodeLhs(condition);
    else if (NodeKind(condition) == NK_EQ && cc_is_zero(NodeRhs(condition)))
        tested = NodeLhs(condition);
    else if (NodeKind(condition) == NK_EQ && cc_is_zero(NodeLhs(condition)))
        tested = NodeRhs(condition);
    while (tested && NodeKind(tested) == NK_CAST)
        tested = NodeLhs(tested);
    return tested;
}

[[cccc::comptime]] void cc_statement(struct CcFn *f, Node *statement) {
    int kind = NodeKind(statement);
    if (kind == NK_BLOCK) {
        cc_sequence(f, statement);
    } else if (kind == NK_EXPR_STMT) {
        cc_feed(f, NodeLhs(statement));
    } else if (kind == NK_IF && !NodeElse(statement) &&
               cc_exits(NodeThen(statement))) {
        // Leaving on a null pointer does not end its run: there is nothing to
        // compare on that path.
        Node *tested = cc_tested_null(NodeCond(statement));
        int left = 0;
        for (int i = 0; i < f->nlive; i++) {
            struct CcRun *run = &f->run[f->live[i]];
            if (!tested || !cc_same(tested, NodeLhs(run->store)))
                run->open = false;
            if (run->open)
                f->live[left++] = f->live[i];
        }
        f->nlive = left;
    } else {
        cc_close_runs(f);
        // A labelled statement starts a sequence with what follows it.
        if (kind == NK_CASE || kind == NK_LABEL)
            cc_statement(f, NodeLhs(statement));
    }
}

[[cccc::comptime]] void cc_sequence(struct CcFn *f, Node *block) {
    CC_CHILDREN(block, count, kid);
    for (int i = 0; i < count; i++)
        cc_statement(f, kid[i]);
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
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        cc_plan_inits(f, kid[i]);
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
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        cc_plan_statements(f, kid[i], list);
}

// The stores outside a statement list: a comma chain is still a sequence, and
// any other is checked where it happens.
[[cccc::comptime]] void cc_plan_rest(struct CcFn *f, Node *n) {
    if (NodeKind(n) == NK_COMMA) {
        cc_close_runs(f);
        cc_feed(f, n);
        cc_close_runs(f);
    }
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        cc_plan_rest(f, kid[i]);
    if (!cc_run_of(f, n) && cc_is_store(f, n))
        cc_open_run(f, n, n);
}

// The assignments into checked pointers, which bounds the runs.
[[cccc::comptime]] int cc_count_stores(struct CcFn *f, Node *n) {
    int total = NodeKind(n) == NK_ASSIGN &&
                TypeKind(NodeType(NodeLhs(n))) == TK_PTR &&
                cc_stored(f, NodeLhs(n)).type;
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        total += cc_count_stores(f, kid[i]);
    return total;
}

[[cccc::comptime]] int cc_count_assigns(Node *n) {
    int total = NodeKind(n) == NK_ASSIGN;
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        total += cc_count_assigns(kid[i]);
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
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        cc_plan_declarations(f, kid[i]);
    if (NodeKind(n) != NK_BLOCK)
        return;
    bool sized = false;
    for (int i = 0; i < count; i++) {
        Node *statement = kid[i];
        bool  plain     = NodeKind(statement) == NK_EXPR_STMT;
        Node *value     = plain ? NodeLhs(statement) : 0;
        if (sized && value && cc_run_of(f, value))
            cc_run_of(f, value)->alloc = false;
        sized = value && cc_sizes(value);
    }
}

// Runs by the node their check follows, in the order they were opened.
[[cccc::comptime]] void cc_index_anchors(struct CcFn *f) {
    for (int i = f->nrun - 1; i >= 0; i--) {
        int *head      = cc_map_at(&f->byanchor, f->run[i].anchor);
        f->run[i].next = *head;
        *head          = i + 1;
    }
}

// Takes the source's range with the stored value, and builds the check.
[[cccc::comptime]] void cc_forget_seen(struct CcFn *f, Node *assign);

[[cccc::comptime]] void cc_store_checked(struct CcFn *f, struct CcRun *run) {
    Node *assign = run->store;
    Node *lvalue = NodeLhs(assign);
    Node *value  = NodeRhs(assign);
    Node *ahead  = 0, *before = 0, *lo = 0, *hi = 0, *end = 0;
    struct CcScope scope = {f->fn, 0, 0};
    int            position;
    if (NodeKind(lvalue) == NK_MEMBER) {
        cc_once(&ahead, NodeLhs(lvalue));
        scope.object = cc_enclosing(NodeLhs(lvalue));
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
    // What an allocator returned is often stored before the count it is for. It
    // is compared only when the count comes with it, or does not change; a
    // tracked pointer is held to the allocation where it is used.
    bool early = run->alloc && run->anchor == assign &&
                 cc_run_names(run, 0, 0);
    struct CcCarry *local = cc_chained(f, value)
                                ? 0
                                : cc_carry_of(f, cc_root(value));
    struct CcRange  range;
    struct CcString string;
    bool            chars = !cc_open_string(run->d) &&
                 cc_string(f, value, &before, &string);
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
    // The whole string, so that what follows has a range to go by.
    if (chars) {
        string.lo  = lo;
        string.hi  = hi;
        string.end = end;
        before     = cc_then(before,
                             cc_string_range(&string, held,
                                             Quote("(char *)-1"),
                                             TypeIsConst(TypeBase(run->d.type))));
    }
    struct CcKept *kept = cc_kept_of(f, lvalue);
    if (kept)
        before = cc_then(before, Quote("($1 = $2, $3 = $4, $5 = $6)",
                                       CopyNode(kept->lo), CopyNode(lo),
                                       CopyNode(kept->hi), CopyNode(hi),
                                       CopyNode(kept->end), CopyNode(end)));
    NodeSetRhs(assign, MakeCast(MakeComma(before, CopyNode(held)),
                                NodeType(value)));
    cc_forget_seen(f, assign); // before it is moved
    run->check = early ? 0
                       : cc_covers(run->d, &scope, held, lo, hi,
                                   end, false, 0);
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

// ---- Kept ranges -----------------------------------------------------------

// The same for expressions cc_same holds to be one.
[[cccc::comptime]] unsigned long cc_mix(Node *n) {
    int           kind = NodeKind(n);
    unsigned long hash = kind * 31UL;
    if (kind == NK_VAR)
        hash += (unsigned long)NodeVarObj(n);
    if (kind == NK_MEMBER)
        hash += (unsigned long)NodeMember(n);
    if (kind == NK_NUM)
        hash += NodeIntValue(n);
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        hash = hash * 1000003UL ^ cc_mix(kid[i]);
    return hash;
}

[[cccc::comptime]] const void *cc_key(Node *n) {
    return (const void *)(cc_mix(n) | 1);
}

// A slot seen and refused has an entry with no locals.
[[cccc::comptime]] struct CcKept *cc_slot_of(struct CcFn *f, Node *slot) {
    if (!f->held_slot.key)
        return 0;
    const void *key = cc_key(slot);
    for (int at = cc_map_slot(&f->held_slot, key);
         (at = cc_map_find(&f->held_slot, key, at)) >= 0;
         at = (at + 1) & f->held_slot.mask) {
        struct CcKept *kept = &f->kept[f->held_slot.value[at] - 1];
        if (cc_same(kept->slot, slot))
            return kept;
    }
    return 0;
}

[[cccc::comptime]] struct CcKept *cc_kept_of(struct CcFn *f, Node *slot) {
    struct CcKept *kept = cc_slot_of(f, slot);
    return kept && kept->lo ? kept : 0;
}

// Whether `outer` is `slot`, or a struct it is a member of.
[[cccc::comptime]] bool cc_holds(Node *outer, Node *slot) {
    for (;;) {
        if (cc_same(outer, slot))
            return true;
        if (NodeKind(slot) != NK_MEMBER)
            return false;
        slot = NodeLhs(slot);
    }
}

[[cccc::comptime]] bool cc_taken_itself(struct CcFn *f, Node *slot) {
    const void *key = cc_key(slot);
    for (int at = cc_map_slot(&f->taken_slot, key);
         (at = cc_map_find(&f->taken_slot, key, at)) >= 0;
         at = (at + 1) & f->taken_slot.mask)
        if (cc_same(f->taken[f->taken_slot.value[at] - 1], slot))
            return true;
    return false;
}

// Collects what may change unseen: whose address is taken, or `asm` names.
[[cccc::comptime]] void cc_find_taken(struct CcFn *f, Node *n, bool in_asm) {
    int  kind  = NodeKind(n);
    bool taken = kind == NK_ADDR && !NodeIsRmwAddress(n);
    if (taken || (in_asm && kind == NK_VAR)) {
        if (f->taken) {
            Node *slot = taken ? NodeLhs(n) : n;
            if (!cc_taken_itself(f, slot)) {
                f->taken[f->ntaken++] = slot;
                cc_map_add(&f->taken_slot, cc_key(slot), f->ntaken);
            }
        } else {
            f->ntaken++;
        }
    }
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        cc_find_taken(f, kid[i], in_asm || kind == NK_ASM);
}

[[cccc::comptime]] bool cc_taken(struct CcFn *f, Node *slot) {
    for (;;) {
        if (cc_taken_itself(f, slot))
            return true;
        if (NodeKind(slot) != NK_MEMBER)
            return false;
        slot = NodeLhs(slot);
    }
}

// Whether `slot` is a local or parameter, or a member of a local struct, that
// only this function changes.
[[cccc::comptime]] bool cc_private(struct CcFn *f, Node *slot) {
    Node *at = slot;
    while (NodeKind(at) == NK_MEMBER) {
        at = NodeLhs(at);
        if (TypeKind(NodeType(at)) != TK_STRUCT)
            return false;
    }
    if (NodeKind(at) != NK_VAR)
        return false;
    Obj *var = NodeVarObj(at);
    int  unused;
    return (cc_is_local(f, var) ||
            cc_param_owner(f->fn, var, &unused)) &&
           !ObjIsStatic(var) && !ObjIsCaptured(var) &&
           !TypeIsVolatile(ObjType(var)) && !TypeIsVolatile(NodeType(slot)) &&
           !TypeIsAtomic(NodeType(slot)) && !cc_taken(f, slot);
}

// The private pointers that are stored into and whose bounds name something.
[[cccc::comptime]] void cc_find_kept(struct CcFn *f, Node *n) {
    Node *lvalue = NodeKind(n) == NK_ASSIGN && !cc_steps(n) ? NodeLhs(n) : 0;
    if (lvalue && (NodeKind(lvalue) == NK_VAR ||
                   NodeKind(lvalue) == NK_MEMBER) &&
        !cc_slot_of(f, lvalue)) {
        struct CcRun run = {n};
        int          unused;
        run.d = cc_stored(f, lvalue);
        if (NodeKind(lvalue) == NK_VAR)
            run.owner = cc_param_owner(f->fn, NodeVarObj(lvalue), &unused);
        if (run.d.type && cc_run_names(&run, 0, 0)) {
            struct CcKept kept = {CopyNode(lvalue)};
            if (cc_private(f, lvalue)) {
                Type *type = MakePointer(GetType("char"));
                kept.lo    = MakeLocalVarUnique(type);
                kept.hi    = MakeLocalVarUnique(type);
                kept.end   = MakeLocalVarUnique(type);
            }
            f->kept[f->nkept++] = kept;
            cc_map_add(&f->held_slot, cc_key(lvalue), f->nkept);
        }
    }
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        cc_find_kept(f, kid[i]);
}

// Every kept range starts out as no range.
[[cccc::comptime]] void cc_start_kept(struct CcFn *f) {
    for (int i = 0; i < f->nkept; i++)
        if (f->kept[i].lo)
            cc_prepend(f, Quote("$1 = (char *)1, $2 = 0, $3 = 0;",
                            CopyNode(f->kept[i].lo), CopyNode(f->kept[i].hi),
                            CopyNode(f->kept[i].end)));
}

// A write the runs do not cover: a pointer given something of unknown range,
// or a whole struct replaced, leaves no range.
[[cccc::comptime]] void cc_drop_kept(struct CcFn *f, Node *assign) {
    Node *lvalue = NodeLhs(assign), *drops = 0;
    bool  whole  = TypeKind(NodeType(lvalue)) == TK_STRUCT;
    struct CcKept *one = whole ? 0 : cc_kept_of(f, lvalue);
    for (int i = 0; i < (whole ? f->nkept : one != 0); i++) {
        struct CcKept *kept = whole ? &f->kept[i] : one;
        if (kept->lo && (!whole || cc_holds(lvalue, kept->slot)))
            drops = cc_then(drops, Quote("($1 = (char *)1, $2 = 0, $3 = 0)",
                                         CopyNode(kept->lo),
                                         CopyNode(kept->hi),
                                         CopyNode(kept->end)));
    }
    if (!drops)
        return;
    if (whole) {
        ReplaceNode(assign, MakeComma(drops, cc_move(assign)));
        return;
    }
    // After the value, which may read the pointer under its old range.
    Node *value = NodeRhs(assign);
    Node *held  = MakeLocalVarUnique(TypeUnqualified(NodeType(value)));
    Node *next  = MakeAssign(held, cc_move(value));
    NodeSetRhs(assign, MakeCast(MakeComma(MakeComma(next, drops),
                                          CopyNode(held)),
                                NodeType(value)));
}

// ---- Scanned strings -------------------------------------------------------

[[cccc::comptime]] void cc_add_seen(struct CcFn *f, Obj *var) {
    Type *type = MakePointer(GetType("char"));
    f->seen[f->nseen++] = (struct CcSeen){var, MakeLocalVarUnique(type),
                                          MakeLocalVarUnique(type)};
    cc_map_add(&f->scanned, var, f->nseen);
}

// The locals and parameters whose scans are remembered: each private one that
// is an unbounded string, or may be given one.
[[cccc::comptime]] void cc_find_seen(struct CcFn *f, Node *n) {
    if (NodeKind(n) == NK_VAR && cc_open_string(cc_decl_of(f->fn, n)) &&
        !cc_seen_of(f, n) && cc_private(f, n))
        cc_add_seen(f, NodeVarObj(n));
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        cc_find_seen(f, kid[i]);
}

[[cccc::comptime]] void cc_start_seen(struct CcFn *f) {
    for (int i = 0; i < f->nseen; i++)
        cc_prepend(f, Quote("$1 = 0, $2 = 0;", CopyNode(f->seen[i].from),
                            CopyNode(f->seen[i].to)));
}

// A pointer given a new value is scanned afresh.
[[cccc::comptime]] void cc_forget_seen(struct CcFn *f, Node *assign) {
    struct CcSeen *seen = cc_seen_of(f, NodeLhs(assign));
    if (!seen)
        return;
    Node *value = NodeRhs(assign);
    Node *held  = MakeLocalVarUnique(TypeUnqualified(NodeType(value)));
    Node *next  = MakeAssign(held, cc_move(value));
    next = MakeComma(next, Quote("($1 = 0)", CopyNode(seen->from)));
    NodeSetRhs(assign, MakeCast(MakeComma(next, CopyNode(held)),
                                NodeType(value)));
}

// Runs the checks that were waiting for `n`.
[[cccc::comptime]] void cc_finish_runs(struct CcFn *f, Node *n) {
    Node *checks = 0;
    for (int i = f->nrun ? cc_map_get(&f->byanchor, n) : 0; i; i = f->run[i - 1].next) {
        struct CcRun *run = &f->run[i - 1];
        if (!run->check)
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
