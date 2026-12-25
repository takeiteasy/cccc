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

// Builds the flow graph from a function's tree. Part of <cccc/borrow.h>.

#ifndef __CCCC_BORROW_BUILD_H
#define __CCCC_BORROW_BUILD_H

#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <cccc/reflection.h>

// A value is the slot that holds it, or one of these.
#define CBX_OTHER -1
#define CBX_NULL  -2

#define CB_MAX_PLACES 64

[[cccc::comptime]] int  cb_value(struct CbFn *f, Node *n);
[[cccc::comptime]] void cb_stmt(struct CbFn *f, Node *n);
[[cccc::comptime]] void cb_cond(struct CbFn *f, Node *n, int yes, int no);

[[cccc::comptime]] bool cb_is_pointer(Type *type) {
    return type && TypeKind(type) == TK_PTR;
}

[[cccc::comptime]] bool cb_is_array(Type *type) {
    return type && (TypeKind(type) == TK_ARRAY || TypeKind(type) == TK_VLA);
}

[[cccc::comptime]] Node *cb_uncast(Node *n) {
    while (n && NodeKind(n) == NK_CAST)
        n = NodeLhs(n);
    return n;
}

// Two ids: the block this step made last, and the one it made before.
[[cccc::comptime]] int cb_object(struct CbFn *f) {
    for (int i = 0; i < 2; i++) {
        CB_GROW(f, origin, nobject, origin_cap);
        f->origin[f->nobject++] = -1;
    }
    return f->nobject - 2;
}

[[cccc::comptime]] void cb_put(struct CbFn *f, int slot, int value, Node *at) {
    if (value >= 0)
        cb_step(f, CBO_COPY, slot, value, at);
    else
        cb_step(f, CBO_SET, slot, value == CBX_NULL ? CBV_NULL : CBV_OTHER, at);
}

// ---- Variables and places --------------------------------------------------

[[cccc::comptime]] int cb_add_place(struct CbFn *f, int slot) {
    f->slot[slot].place = true;
    CB_GROW(f, place, nplace, place_cap);
    f->place[f->nplace++] = slot;
    return slot;
}

[[cccc::comptime]] void cb_stands_for(struct CbFn *f, int slot) {
    int id                = cb_object(f);
    f->slot[slot].known   = id;
    f->origin[id]         = slot;
    f->origin[id + 1]     = slot;
}

// The slot that stands for a struct that owns something, or -1.
[[cccc::comptime]] int cb_whole(struct CbFn *f, Obj *var) {
    int known = cb_map_get(&f->wholes, var);
    if (known)
        return known - 2;
    int kind = TypeKind(ObjType(var)), slot = -1;
    if ((kind == TK_STRUCT || kind == TK_UNION) && cb_type_owns(ObjType(var))) {
        slot                 = cb_slot(f, var);
        f->slot[slot].whole  = true;
        f->slot[slot].fixed  = TypeIsConst(ObjType(var));
        f->slot[slot].global = !ObjIsLocal(var) && !f->slot[slot].fixed;
        cb_stands_for(f, slot);
    }
    cb_map_add(&f->wholes, var, slot + 2);
    return slot;
}

// The slot of a pointer variable, or -1 for what is not followed.
[[cccc::comptime]] int cb_variable(struct CbFn *f, Obj *var) {
    int known = cb_map_get(&f->vars, var);
    if (known)
        return known - 2;
    Type *type = ObjType(var);
    int   slot = -1;
    if (cb_is_pointer(type) && TypeKind(TypeBase(type)) != TK_FUNC &&
        !TypeIsVolatile(type) && !TypeIsAtomic(type) && !ObjIsCaptured(var)) {
        slot = cb_slot(f, var);
        if (!ObjIsLocal(var)) {
            cb_add_place(f, slot);
            cb_stands_for(f, slot);
            f->slot[slot].global   = true;
            f->slot[slot].owned    = ParamHasAttr(type, "owned");
            f->slot[slot].nullable = ParamHasAttr(type, "nullable");
        }
    }
    cb_map_add(&f->vars, var, slot + 2);
    return slot;
}

[[cccc::comptime]] bool cb_same_place(Node *a, Node *b) {
    for (;; a = NodeLhs(a), b = NodeLhs(b)) {
        a = cb_uncast(a);
        b = cb_uncast(b);
        if (NodeKind(a) != NodeKind(b))
            return false;
        if (NodeKind(a) == NK_VAR)
            return NodeVarObj(a) == NodeVarObj(b);
        if (NodeKind(a) == NK_MEMBER && NodeMember(a) != NodeMember(b))
            return false;
    }
}

// The variable a path of members and `*` starts from, or NULL for another
// expression.
[[cccc::comptime]] Obj *cb_place_root(Node *n) {
    for (;; n = NodeLhs(n)) {
        n        = cb_uncast(n);
        int kind = NodeKind(n);
        if (kind == NK_VAR)
            return ObjIsFunction(NodeVarObj(n)) ? 0 : NodeVarObj(n);
        if (kind != NK_MEMBER && kind != NK_DEREF)
            return 0;
        if (kind == NK_DEREF && cb_is_array(NodeType(cb_uncast(NodeLhs(n)))))
            return 0;
    }
}

[[cccc::comptime]] int cb_place(struct CbFn *f, Node *n);

// The slot of the pointer, or the struct, that a place is read from.
[[cccc::comptime]] int cb_base(struct CbFn *f, Node *n) {
    n = cb_uncast(n);
    while (NodeKind(n) == NK_MEMBER)
        n = cb_uncast(NodeLhs(n));
    if (NodeKind(n) == NK_VAR)
        return cb_whole(f, NodeVarObj(n));
    Node *from = cb_uncast(NodeLhs(n));
    return NodeKind(from) == NK_VAR ? cb_variable(f, NodeVarObj(from))
                                    : cb_place(f, from);
}

[[cccc::comptime]] bool cb_marked(Node *n, const char *mark) {
    n = cb_uncast(n);
    return ParamHasAttr(NodeType(n), mark) ||
           (NodeKind(n) == NK_MEMBER && NodeMember(n) &&
            MemberHasAttr(NodeMember(n), mark));
}

[[cccc::comptime]] int cb_place(struct CbFn *f, Node *n) {
    Type *type = NodeType(n);
    if (!cb_is_pointer(type) || TypeKind(TypeBase(type)) == TK_FUNC ||
        TypeIsVolatile(type) || TypeIsAtomic(type))
        return -1;
    Obj *root = cb_place_root(n);
    if (!root)
        return -1;
    for (int i = 0; i < f->nplace; i++)
        if (f->slot[f->place[i]].path &&
            cb_same_place(f->slot[f->place[i]].path, n))
            return f->place[i];
    if (f->nplace >= CB_MAX_PLACES)
        return -1;
    int from           = cb_variable(f, root);
    int base           = cb_base(f, n);
    int slot           = cb_add_place(f, cb_slot(f, 0));
    f->slot[slot].path = n;
    f->slot[slot].root = from;
    f->slot[slot].base = base;
    f->slot[slot].owned    = cb_marked(n, "owned");
    f->slot[slot].nullable = cb_marked(n, "nullable");
    cb_stands_for(f, slot);
    if (from >= 0) {
        f->slot[slot].next   = f->slot[from].places;
        f->slot[from].places = slot;
    }
    return slot;
}

// What a hidden `T *tmp = &a` stands for.
[[cccc::comptime]] Node *cb_alias(struct CbFn *f, Node *n) {
    n = cb_uncast(n);
    if (NodeKind(n) != NK_VAR)
        return 0;
    for (int i = f->nalias - 1; i >= 0; i--)
        if (f->alias[i] == NodeVarObj(n))
            return f->target[i];
    return 0;
}

[[cccc::comptime]] void cb_add_alias(struct CbFn *f, Obj *var, Node *target) {
    if (f->nalias == f->alias_cap) {
        f->alias_cap = f->alias_cap * 2 + 16;
        f->alias     = realloc(f->alias, f->alias_cap * sizeof *f->alias);
        f->target    = realloc(f->target, f->alias_cap * sizeof *f->target);
    }
    f->alias[f->nalias]    = var;
    f->target[f->nalias++] = target;
}

[[cccc::comptime]] int cb_address(struct CbFn *f, Node *n);

// Runs what finding an lvalue takes, and returns the slot it is, or -1.
[[cccc::comptime]] int cb_lvalue(struct CbFn *f, Node *n) {
    int kind = NodeKind(n);
    if (kind == NK_VAR)
        return ObjIsFunction(NodeVarObj(n)) ? -1 : cb_variable(f, NodeVarObj(n));
    if (kind == NK_MEMBER) {
        cb_lvalue(f, NodeLhs(n));
        return cb_place(f, n);
    }
    if (kind == NK_DEREF) {
        Node *target = f->nalias ? cb_alias(f, NodeLhs(n)) : 0;
        if (target)
            return cb_lvalue(f, target);
        int from = cb_value(f, NodeLhs(n));
        if (from >= 0)
            cb_step(f, CBO_DEREF, from, 0, n);
        return cb_place(f, n);
    }
    cb_value(f, n);
    return -1;
}

// `&n`, which reads nothing of `n` itself.
[[cccc::comptime]] int cb_address(struct CbFn *f, Node *n) {
    n        = cb_uncast(n);
    int kind = NodeKind(n);
    if (kind == NK_DEREF)
        return cb_value(f, NodeLhs(n));
    if (kind == NK_MEMBER)
        return cb_address(f, NodeLhs(n));
    if (kind == NK_VAR)
        return ObjIsFunction(NodeVarObj(n)) ? CBX_OTHER
                                            : cb_whole(f, NodeVarObj(n));
    return cb_value(f, n);
}

[[cccc::comptime]] void cb_take_address(struct CbFn *f, Node *n) {
    n = cb_uncast(n);
    if (NodeKind(n) != NK_VAR || ObjIsFunction(NodeVarObj(n)))
        return;
    int slot = cb_variable(f, NodeVarObj(n));
    if (slot >= 0)
        f->slot[slot].lost = true;
}

// ---- Expressions -----------------------------------------------------------

// A store that others may see changes what every other place holds.
[[cccc::comptime]] void cb_clobber(struct CbFn *f, Type *type, Node *at) {
    int kind = type ? TypeKind(type) : TK_VOID;
    if (kind == TK_PTR || kind == TK_STRUCT || kind == TK_UNION)
        cb_step(f, CBO_LOSEALL, 0, 0, at);
}

[[cccc::comptime]] int cb_assign(struct CbFn *f, Node *n) {
    Node *lhs = NodeLhs(n), *rhs = NodeRhs(n);
    Node *from = cb_uncast(rhs);
    if (NodeKind(from) == NK_ADDR && NodeIsRmwAddress(from)) {
        cb_address(f, NodeLhs(from));
        cb_add_alias(f, NodeVarObj(lhs), NodeLhs(from));
        return CBX_OTHER;
    }
    int value = cb_value(f, rhs);
    int slot  = cb_lvalue(f, lhs);
    if (slot >= 0 && !f->slot[slot].place) {
        cb_put(f, slot, value, n);
        if (!f->slot[slot].declared) {
            CB_GROW(f, loose, nloose, loose_cap);
            f->loose[f->nloose++] = slot;
        }
        return slot;
    }
    bool pointer = cb_is_pointer(NodeType(lhs));
    if (value >= 0 && pointer)
        cb_step(f, CBO_STORE, value, cb_marked(lhs, "owned"), n);
    if (slot >= 0)
        cb_step(f, CBO_EMPTY, slot, 0, n);
    if (slot >= 0 || NodeKind(lhs) != NK_VAR)
        cb_clobber(f, NodeType(lhs), n);
    if (slot >= 0)
        cb_put(f, slot, value, n);
    return value >= 0 || value == CBX_NULL ? value : slot;
}

[[cccc::comptime]] bool cb_param_has(Type *type, int i, const char *name) {
    return type && i < TypeParamCount(type) &&
           ParamHasAttr(TypeParamAt(type, i), name);
}

// `T *@owned *out`: the call makes the pointer it leads to an owner.
[[cccc::comptime]] bool cb_param_makes(Type *type, int i) {
    if (!type || i >= TypeParamCount(type))
        return false;
    Type *param = TypeParamAt(type, i);
    return cb_is_pointer(param) && cb_is_pointer(TypeBase(param)) &&
           ParamHasAttr(TypeBase(param), "owned");
}

// Whether a libc call may write a struct's members through this argument.
[[cccc::comptime]] bool cb_fills(Type *type, int i, Node *arg) {
    if (!type || i >= TypeParamCount(type))
        return false;
    Type *param = TypeParamAt(type, i);
    while (NodeKind(arg) == NK_CAST)
        arg = NodeLhs(arg);
    Type *from = NodeType(arg);
    if (TypeKind(param) != TK_PTR || TypeIsConst(TypeBase(param)) || !from ||
        !TypeBase(from))
        return false;
    int kind = TypeKind(TypeBase(from));
    return kind == TK_STRUCT || kind == TK_UNION;
}

// Whether two places are different members of one struct.
[[cccc::comptime]] bool cb_apart(Node *a, Node *b) {
    a = cb_uncast(a);
    b = cb_uncast(b);
    if (NodeKind(a) == NK_ADDR)
        a = NodeLhs(a);
    if (NodeKind(b) == NK_ADDR)
        b = NodeLhs(b);
    Obj *root = cb_place_root(a);
    if (!root || cb_place_root(b) != root)
        return false;
    for (a = cb_uncast(a); NodeKind(a) != NK_VAR; a = cb_uncast(NodeLhs(a)))
        for (Node *to = cb_uncast(b);
             NodeKind(a) == NK_MEMBER && NodeKind(to) != NK_VAR;
             to = cb_uncast(NodeLhs(to)))
            if (NodeKind(to) == NK_MEMBER && NodeMember(a) != NodeMember(to) &&
                TypeKind(NodeType(NodeLhs(a))) == TK_STRUCT &&
                cb_same_place(NodeLhs(a), NodeLhs(to)))
                return true;
    return false;
}

[[cccc::comptime]] int cb_call(struct CbFn *f, Node *n) {
    Obj  *fn   = NodeKind(n) == NK_FUNCALL ? cb_callee(n) : 0;
    Type *type = cb_function_type(n);
    if (!fn)
        cb_value(f, CallCallee(n));
    else if (cb_returns_twice(fn))
        f->opaque = n;
    const struct CbLibc *row   = cb_libc(fn);
    int                  count = CallArgCount(n);
    int                 *value = __builtin_alloca((count + 1) * sizeof(int));
    char                *how   = __builtin_alloca(count + 1);
    bool                *changes = __builtin_alloca(count + 1);
    bool                 ended = false, filled = false;
    for (int i = 0; i < count; i++) {
        how[i] = 'k';
        if (row) {
            if (row->args[0] && !ended)
                ended = !row->args[i];
            how[i] = ended || !row->args[0] ? '-' : row->args[i];
        }
        if (cb_param_has(type, i, "owned"))
            how[i] = 'h';
        else if (cb_param_makes(type, i))
            how[i] = 'o';
        else if (!row && fn && ObjRegion(fn, "borrowed"))
            how[i] = '-';
        Node *arg  = CallArgAt(n, i);
        changes[i] = !row && how[i] != 'o' &&
                     cb_may_change(type && i < TypeParamCount(type)
                                       ? TypeParamAt(type, i)
                                       : 0,
                                   arg);
        filled     = filled || (row && how[i] == '-' && cb_fills(type, i, arg));
        if (changes[i] && !cb_is_pointer(NodeType(arg)) &&
            !cb_is_array(NodeType(arg)) && cb_place_root(arg)) {
            // A struct by value: what it owns is passed, not the struct.
            how[i] = 'v';
            cb_lvalue(f, cb_uncast(arg));
            value[i] = cb_base(f, arg);
        } else if (how[i] == 'o' || how[i] == 'g') {
            Node *made = cb_uncast(arg);
            value[i]   = -1;
            if (NodeKind(made) == NK_ADDR) {
                Node *to = cb_uncast(NodeLhs(made));
                value[i] = NodeKind(to) == NK_VAR
                               ? cb_variable(f, NodeVarObj(to))
                               : cb_lvalue(f, to);
            } else
                cb_value(f, arg);
        } else
            value[i] = cb_value(f, arg);
    }
    for (int i = 0; i < count; i++)
        if (value[i] >= 0 && (how[i] == '-' || how[i] == 'k'))
            cb_step(f, CBO_PASS, value[i],
                    how[i] == '-' ? CBP_BORROW : CBP_UNKNOWN, n);
    bool moves = row && row->result == 'r';
    for (int i = 0; i < count; i++)
        if (value[i] >= 0 && (how[i] == 'h' || (how[i] == 'f' && !moves)))
            cb_step(f, CBO_RELEASE, value[i], how[i] == 'h', n)->c =
                cb_object(f);
    for (int i = 0; i < count; i++)
        for (int j = i + 1; j < count; j++)
            if (value[i] >= 0 && value[j] >= 0 && (changes[i] || changes[j]) &&
                !cb_apart(CallArgAt(n, i), CallArgAt(n, j)))
                cb_step(f, CBO_OVERLAP, value[i], value[j], n)->c =
                    CBC_ARGS(i, j) | (changes[i] ? CBC_FIRST : 0) |
                    (changes[j] ? CBC_SECOND : 0);
    for (int i = 0; i < count; i++)
        if (value[i] >= 0 && changes[i])
            cb_step(f, CBO_CHANGE, value[i], i, n);
    if (!row)
        cb_step(f, CBO_GLOBALS, 0, 0, n);
    if (!row || row->result == 'a' || filled)
        cb_step(f, CBO_LOSEALL, 0, 0, n);
    for (int i = 0; i < count; i++)
        if (value[i] >= 0 && (how[i] == 'o' || how[i] == 'g')) {
            if (how[i] == 'g' || f->slot[value[i]].place)
                cb_step(f, CBO_LOSE, value[i], 0, n);
            cb_step(f, CBO_ALLOC, value[i],
                    !row && TypeKind(NodeType(n)) == TK_VOID ? CBA_MADE
                                                             : CBA_TOLD,
                    n)
                ->c = cb_object(f);
            if (f->slot[value[i]].place)
                cb_step(f, CBO_STORE, value[i], 1, n);
        }
    if (CallIsNoreturn(n)) {
        cb_cut(f);
        return CBX_OTHER;
    }
    Type *result = NodeType(n);
    if (!cb_is_pointer(result))
        return CBX_OTHER;
    if (row && row->result == 'a')
        return count ? value[0] : CBX_OTHER;
    Type *returned = type ? TypeReturnType(type) : 0;
    bool  nullable = returned && ParamHasAttr(returned, "nullable");
    bool  owned    = returned && ParamHasAttr(returned, "owned");
    if (owned || (row && (row->result == 'o' || moves))) {
        int            slot = cb_temp(f);
        struct CbStep *s;
        if (moves && value[0] >= 0)
            s = cb_step(f, CBO_REALLOC, slot, value[0], n);
        else
            s = cb_step(f, CBO_ALLOC, slot,
                        nullable || !owned ? CBA_MAYBE : CBA_MADE, n);
        s->c = cb_object(f);
        return slot;
    }
    if (nullable) {
        int slot                                = cb_temp(f);
        cb_step(f, CBO_EXTERN, slot, CBE_MAYBE, n)->c = cb_object(f);
        return slot;
    }
    if (TypeKind(TypeBase(result)) == TK_FUNC)
        return CBX_OTHER;
    int slot                                       = cb_temp(f);
    cb_step(f, CBO_EXTERN, slot, CBE_UNTOLD, n)->c = cb_object(f);
    return slot;
}

// A condition whose value is kept: both ways, joined again.
[[cccc::comptime]] int cb_test(struct CbFn *f, Node *n) {
    int yes = cb_block(f), no = cb_block(f), after = cb_block(f);
    cb_cond(f, n, yes, no);
    cb_enter(f, yes);
    cb_edge(f, yes, after);
    cb_enter(f, no);
    cb_edge(f, no, after);
    cb_enter(f, after);
    return CBX_OTHER;
}

[[cccc::comptime]] void cb_arm(struct CbFn *f, Node *n, int into, int after) {
    int depth = f->depth, loose = f->nloose;
    int value = cb_value(f, n);
    if (into >= 0)
        cb_put(f, into, value, n);
    cb_settle(f, depth, loose, n);
    f->depth  = depth;
    f->nloose = loose;
    cb_edge(f, f->at, after);
}

[[cccc::comptime]] int cb_statement_value(struct CbFn *f, Node *n) {
    int into  = cb_is_pointer(NodeType(n)) ? cb_temp(f) : CBX_OTHER;
    int outer = cb_open_scope(f);
    for (Node *s = NodeBody(n); s; s = NodeNext(s)) {
        if (into < 0 || NodeNext(s) || NodeKind(s) != NK_EXPR_STMT) {
            cb_stmt(f, s);
            continue;
        }
        int depth = f->depth, loose = f->nloose;
        cb_put(f, into, cb_value(f, NodeLhs(s)), s);
        cb_settle(f, depth, loose, s);
        f->depth  = depth;
        f->nloose = loose;
    }
    cb_leave(f, f->inside, outer, 0);
    f->inside = outer;
    return into;
}

// Runs `n` and returns what holds its value, if that is a pointer.
[[cccc::comptime]] int cb_value(struct CbFn *f, Node *n) {
    if (!n)
        return CBX_OTHER;
    int kind = NodeKind(n);
    switch (kind) {
        case NK_NUM:
            return TypeKind(NodeType(n)) != TK_DOUBLE &&
                           TypeKind(NodeType(n)) != TK_FLOAT &&
                           TypeKind(NodeType(n)) != TK_LDOUBLE &&
                           !NodeIntValue(n)
                       ? CBX_NULL
                       : CBX_OTHER;
        case NK_VAR:
        case NK_MEMBER:
        case NK_DEREF: {
            if (cb_is_array(NodeType(n)))
                return cb_address(f, n);
            int slot = cb_lvalue(f, n);
            if (!cb_is_pointer(NodeType(n)))
                return CBX_OTHER;
            if (slot >= 0 && f->slot[slot].place)
                cb_step(f, CBO_KNOW, slot, 0, n)->c = f->slot[slot].known;
            return slot;
        }
        case NK_ADDR:
            if (!NodeIsRmwAddress(n))
                cb_take_address(f, NodeLhs(n));
            return cb_address(f, NodeLhs(n));
        case NK_CAST: {
            Type *to = NodeType(n), *from = NodeType(NodeLhs(n));
            if (TypeKind(to) == TK_BOOL && cb_is_pointer(from))
                return cb_test(f, NodeLhs(n));
            int value = cb_value(f, NodeLhs(n));
            if (cb_is_pointer(to) || value == CBX_NULL)
                return value;
            // As an integer it can go anywhere.
            if (value >= 0 && TypeKind(to) != TK_VOID)
                cb_step(f, CBO_PASS, value, CBP_UNKNOWN, n);
            return CBX_OTHER;
        }
        case NK_ASSIGN:
            return cb_assign(f, n);
        case NK_COMMA:
            cb_value(f, NodeLhs(n));
            return cb_value(f, NodeRhs(n));
        case NK_ADD:
        case NK_SUB: {
            int a = cb_value(f, NodeLhs(n)), b = cb_value(f, NodeRhs(n));
            if (!cb_is_pointer(NodeType(n)))
                return CBX_OTHER;
            return a >= 0 ? a : b >= 0 ? b : CBX_OTHER;
        }
        case NK_COND: {
            int into = cb_is_pointer(NodeType(n)) ? cb_temp(f) : CBX_OTHER;
            int yes = cb_block(f), no = cb_block(f), after = cb_block(f);
            cb_cond(f, NodeCond(n), yes, no);
            cb_enter(f, yes);
            cb_arm(f, NodeThen(n), into, after);
            cb_enter(f, no);
            cb_arm(f, NodeElse(n), into, after);
            cb_enter(f, after);
            return into;
        }
        case NK_LOGAND:
        case NK_LOGOR:
            return cb_test(f, n);
        case NK_EQ:
        case NK_NE:
            if (cb_is_pointer(NodeType(NodeLhs(n))) ||
                cb_is_pointer(NodeType(NodeRhs(n))))
                return cb_test(f, n);
            break;
        case NK_NOT:
            return cb_test(f, NodeLhs(n));
        case NK_STMT_EXPR:
            return cb_statement_value(f, n);
        case NK_FUNCALL:
        case NK_BLOCK_CALL:
            return cb_call(f, n);
        case NK_MEMZERO: {
            Obj *var  = NodeVarObj(n);
            int  slot = var ? cb_variable(f, var) : -1;
            if (slot >= 0)
                cb_step(f, CBO_SET, slot, CBV_NULL, n);
            return CBX_OTHER;
        }
        case NK_UNREACHABLE:
            cb_cut(f);
            return CBX_OTHER;
        case NK_ASM:
        case NK_GOTO_EXPR:
            f->opaque = n;
            return CBX_OTHER;
        case NK_LT:
        case NK_LE:
        case NK_DYNOBJ_SIZE:
        case NK_BLOCK_LITERAL:
        case NK_NULL_EXPR:
            break;
        default: {
            // What is not known may keep the pointers it is given.
            CB_CHILDREN(n, count, kid);
            for (int i = 0; i < count; i++) {
                int value = cb_value(f, kid[i]);
                if (value >= 0 && cb_is_pointer(NodeType(kid[i])))
                    cb_step(f, CBO_PASS, value, CBP_UNKNOWN, n);
            }
            if (kind == NK_CAS || kind == NK_EXCH || kind == NK_ASTORE)
                cb_step(f, CBO_LOSEALL, 0, 0, n);
            return CBX_OTHER;
        }
    }
    CB_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        cb_value(f, kid[i]);
    return CBX_OTHER;
}

// Goes to `yes` or `no`, knowing on each which pointer was null.
[[cccc::comptime]] void cb_cond(struct CbFn *f, Node *n, int yes, int no) {
    int depth = f->depth, loose = f->nloose;
    int slot = CBX_OTHER;
    for (;;) {
        int kind = NodeKind(n);
        if (kind == NK_CAST && (TypeKind(NodeType(n)) == TK_BOOL ||
                                !cb_is_pointer(NodeType(NodeLhs(n))))) {
            n = NodeLhs(n);
        } else if (kind == NK_NOT) {
            int other = yes;
            yes       = no;
            no        = other;
            n         = NodeLhs(n);
        } else if (kind == NK_COMMA) {
            cb_value(f, NodeLhs(n));
            n = NodeRhs(n);
        } else if (kind == NK_FUNCALL && cb_callee(n) &&
                   !strcmp(ObjName(cb_callee(n)), "__builtin_expect")) {
            n = CallArgAt(n, 0);
        } else
            break;
    }
    int kind = NodeKind(n);
    if (kind == NK_LOGAND || kind == NK_LOGOR) {
        int second = cb_block(f);
        if (kind == NK_LOGAND)
            cb_cond(f, NodeLhs(n), second, no);
        else
            cb_cond(f, NodeLhs(n), yes, second);
        cb_enter(f, second);
        cb_cond(f, NodeRhs(n), yes, no);
        return;
    }
    if (kind == NK_NUM) {
        cb_edge(f, f->at, cb_value(f, n) == CBX_NULL ? no : yes);
        return;
    }
    if (kind == NK_EQ || kind == NK_NE) {
        int a = cb_value(f, NodeLhs(n)), b = cb_value(f, NodeRhs(n));
        if (a == CBX_NULL)
            slot = b;
        else if (b == CBX_NULL)
            slot = a;
        if (kind == NK_EQ) {
            int other = yes;
            yes       = no;
            no        = other;
        }
    } else
        slot = cb_value(f, n);
    if (slot < 0 && f->depth == depth && f->nloose == loose) {
        cb_edge(f, f->at, yes);
        cb_edge(f, f->at, no);
        return;
    }
    int set = cb_block(f), null = cb_block(f);
    cb_edge(f, f->at, set);
    cb_edge(f, f->at, null);
    cb_enter(f, set);
    if (slot >= 0)
        cb_step(f, CBO_NOTNULL, slot, 0, n);
    cb_settle(f, depth, loose, n);
    cb_edge(f, set, yes);
    cb_enter(f, null);
    if (slot >= 0)
        cb_step(f, CBO_ISNULL, slot, 0, n);
    cb_settle(f, depth, loose, n);
    cb_edge(f, null, no);
    f->depth  = depth;
    f->nloose = loose;
}

// ---- Statements ------------------------------------------------------------

[[cccc::comptime]] void cb_full(struct CbFn *f, Node *n) {
    int depth = f->depth, loose = f->nloose;
    cb_value(f, n);
    cb_settle(f, depth, loose, n);
    f->depth  = depth;
    f->nloose = loose;
    f->nalias = 0;
}

[[cccc::comptime]] void cb_declarations(struct CbFn *f, Node *n) {
    int count = NodeDeclCount(n);
    for (int i = 0; i < count; i++) {
        Obj *var = NodeDeclAt(n, i);
        if (!ObjIsLocal(var))
            continue;
        int slot = cb_variable(f, var);
        if (slot < 0)
            continue;
        f->slot[slot].declared = true;
        cb_declare(f, slot);
        cb_step(f, CBO_SET, slot, CBV_UNSET, n);
    }
    for (Node *s = NodeBody(n); s; s = NodeNext(s))
        cb_stmt(f, s);
    for (int i = 0; i < count; i++) {
        Obj *var  = NodeDeclAt(n, i);
        int  slot = ObjIsLocal(var) ? cb_variable(f, var) : -1;
        if (slot >= 0 && ParamHasAttr(ObjType(var), "owned"))
            cb_step(f, CBO_OWN, slot, 0, n)->c = cb_object(f);
    }
}

[[cccc::comptime]] void cb_loop(struct CbFn *f, Node *n) {
    bool first = NodeKind(n) == NK_DO;
    int  outer = cb_open_scope(f);
    if (NodeInit(n))
        cb_stmt(f, NodeInit(n));
    int head = cb_block(f), body = cb_block(f), next = cb_block(f),
        after = cb_block(f);
    int brk = f->brk, brk_scope = f->brk_scope, cont = f->cont,
        cont_scope = f->cont_scope;
    f->brk         = after;
    f->cont        = next;
    f->brk_scope   = f->inside;
    f->cont_scope  = f->inside;
    cb_edge(f, f->at, first ? body : head);
    if (!first) {
        cb_enter(f, head);
        if (NodeCond(n))
            cb_cond(f, NodeCond(n), body, after);
        else
            cb_edge(f, f->at, body);
        f->nalias = 0;
    }
    cb_enter(f, body);
    if (NodeThen(n))
        cb_stmt(f, NodeThen(n));
    cb_edge(f, f->at, next);
    cb_enter(f, next);
    if (NodeInc(n))
        cb_full(f, NodeInc(n));
    if (first) {
        cb_cond(f, NodeCond(n), body, after);
        f->nalias = 0;
    } else
        cb_edge(f, f->at, head);
    cb_enter(f, after);
    f->brk        = brk;
    f->brk_scope  = brk_scope;
    f->cont       = cont;
    f->cont_scope = cont_scope;
    cb_leave(f, f->inside, outer, 0);
    f->inside = outer;
}

[[cccc::comptime]] void cb_switch(struct CbFn *f, Node *n) {
    cb_full(f, NodeCond(n));
    int   after = cb_block(f), brk = f->brk, brk_scope = f->brk_scope,
        head         = f->head;
    Node *choice     = f->choice;
    f->head          = f->at;
    f->choice        = n;
    f->brk           = after;
    f->brk_scope     = f->inside;
    if (!SwitchDefault(n))
        cb_edge(f, f->at, after);
    cb_cut(f);
    if (NodeThen(n))
        cb_stmt(f, NodeThen(n));
    cb_edge(f, f->at, after);
    cb_enter(f, after);
    f->head      = head;
    f->choice    = choice;
    f->brk       = brk;
    f->brk_scope = brk_scope;
}

[[cccc::comptime]] void cb_leave_function(struct CbFn *f, Node *at) {
    // What `main` holds at the end lasts as long as the program.
    if (!f->main)
        cb_leave(f, f->inside, -1, at);
    cb_step(f, CBO_EXIT, 0, 0, at);
}

[[cccc::comptime]] void cb_stmt(struct CbFn *f, Node *n) {
    switch (NodeKind(n)) {
        case NK_BLOCK: {
            if (NodeIsDeclGroup(n)) {
                cb_declarations(f, n);
                return;
            }
            int outer = cb_open_scope(f);
            for (Node *s = NodeBody(n); s; s = NodeNext(s))
                cb_stmt(f, s);
            cb_leave(f, f->inside, outer, 0);
            f->inside = outer;
            return;
        }
        case NK_EXPR_STMT:
            cb_full(f, NodeLhs(n));
            return;
        case NK_IF: {
            int yes = cb_block(f), no = cb_block(f), after = cb_block(f);
            cb_cond(f, NodeCond(n), yes, no);
            f->nalias = 0;
            cb_enter(f, yes);
            if (NodeThen(n))
                cb_stmt(f, NodeThen(n));
            cb_edge(f, f->at, after);
            cb_enter(f, no);
            if (NodeElse(n))
                cb_stmt(f, NodeElse(n));
            cb_edge(f, f->at, after);
            cb_enter(f, after);
            return;
        }
        case NK_FOR:
        case NK_DO:
            cb_loop(f, n);
            return;
        case NK_SWITCH:
            cb_switch(f, n);
            return;
        case NK_CASE: {
            int here = cb_block(f);
            cb_edge(f, f->at, here);
            cb_edge(f, f->head, here);
            cb_enter(f, here);
            if (CaseBody(n))
                cb_stmt(f, CaseBody(n));
            return;
        }
        case NK_LABEL: {
            int here = cb_block(f);
            cb_edge(f, f->at, here);
            cb_enter(f, here);
            CB_GROW(f, label, nlabel, label_cap);
            f->label[f->nlabel++] =
                (struct CbJump){here, f->inside, n, LabelName(n)};
            if (NodeLhs(n))
                cb_stmt(f, NodeLhs(n));
            return;
        }
        case NK_GOTO: {
            int kind = GotoJumpKind(n);
            if (kind == AST_JUMP_GOTO) {
                CB_GROW(f, jump, njump, jump_cap);
                f->jump[f->njump++] =
                    (struct CbJump){f->at, f->inside, n, LabelName(n)};
            } else {
                bool brk = kind == AST_JUMP_BREAK;
                cb_leave(f, f->inside, brk ? f->brk_scope : f->cont_scope, 0);
                cb_edge(f, f->at, brk ? f->brk : f->cont);
            }
            cb_cut(f);
            return;
        }
        case NK_RETURN: {
            int depth = f->depth, loose = f->nloose;
            int value = cb_value(f, NodeLhs(n));
            if (value >= 0 && NodeLhs(n) &&
                cb_is_pointer(NodeType(NodeLhs(n))))
                cb_step(f, CBO_RETURN, value, f->owner, n);
            cb_settle(f, depth, loose, n);
            f->depth  = depth;
            f->nloose = loose;
            f->nalias = 0;
            cb_leave_function(f, n);
            cb_cut(f);
            return;
        }
        default:
            cb_full(f, n);
    }
}

[[cccc::comptime]] void cb_build(struct CbFn *f, Obj *fn) {
    f->fn     = fn;
    f->inside = -1;
    f->main   = !strcmp(ObjName(fn), "main");
    f->owner  = ParamHasAttr(TypeReturnType(ObjType(fn)), "owned");
    cb_enter(f, cb_block(f));
    cb_open_scope(f);
    Type *type = ObjType(fn);
    for (int i = 0; i < FnParamCount(fn); i++) {
        Obj *param = FnParamAt(fn, i);
        int  slot  = cb_variable(f, param);
        if (slot < 0)
            continue;
        f->slot[slot].declared = true;
        cb_declare(f, slot);
        bool           nullable = cb_param_has(type, i, "nullable");
        struct CbStep *s;
        if (cb_param_has(type, i, "owned"))
            s = cb_step(f, CBO_ALLOC, slot, nullable ? CBA_MAYBE : CBA_MADE, 0);
        else
            s = cb_step(f, CBO_EXTERN, slot, nullable ? CBE_MAYBE : CBE_GIVEN,
                        0);
        s->c = cb_object(f);
        if (TypeIsConst(TypeBase(ObjType(param)))) {
            f->slot[slot].fixed = true;
            f->origin[s->c]     = slot;
        }
    }
    cb_stmt(f, FnBody(fn));
    cb_leave_function(f, 0);
    for (int i = 0; i < f->njump; i++) {
        struct CbJump *jump = &f->jump[i];
        for (int k = 0; k < f->nlabel; k++) {
            struct CbJump *label = &f->label[k];
            if (strcmp(jump->label, label->label))
                continue;
            int via = cb_block(f);
            cb_edge(f, jump->block, via);
            cb_enter(f, via);
            cb_leave(f, jump->scope, cb_common_scope(f, jump->scope, label->scope),
                     jump->at);
            cb_edge(f, via, label->block);
            break;
        }
    }
}

#endif // __CCCC_BORROW_BUILD_H
