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

#define CB_MAX_PLACES 64 // and as many made by copies

[[cccc::comptime]] void cb_report(Node *at, const char *format,
                                  const char *name);
[[cccc::comptime]] int  cb_value(struct CbFn *f, Node *n);
[[cccc::comptime]] bool cb_param_has(Type *type, int i, const char *name);
[[cccc::comptime]] void cb_stmt(struct CbFn *f, Node *n);
[[cccc::comptime]] void cb_cond(struct CbFn *f, Node *n, int yes, int no);
[[cccc::comptime]] void cb_tie(struct CbFn *f, int id, int kind, int *value,
                               int count, Node *n);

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

// The slot that `value` was read from, if a temporary holds it, or -1.
[[cccc::comptime]] int cb_read_slot(struct CbFn *f, int value) {
    return value >= 0 && f->slot[value].copy ? f->slot[value].copy - 1 : value;
}

// Two ids: the block this step made last, and the one it made before.
[[cccc::comptime]] int cb_object(struct CbFn *f) {
    for (int i = 0; i < 2; i++) {
        CB_GROW(f, origin, nobject, origin_cap);
        f->origin[f->nobject++] = CBT_NONE;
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

// Follows the memory of a local from here to the end of the scope.
[[cccc::comptime]] int cb_begin(struct CbFn *f, Obj *var, Node *at) {
    CB_GROW(f, local, nlocal, local_cap);
    f->local[f->nlocal] = (struct CbLocal){var, -1, -1};
    cb_map_add(&f->locals, var, f->nlocal + 1);
    cb_declare(f, -f->nlocal - 1);
    cb_step(f, CBO_BEGIN, f->nlocal, 0, at);
    return f->nlocal++;
}

// The place in `local` of a variable whose memory ends with a scope, or -1.
[[cccc::comptime]] int cb_local(struct CbFn *f, Obj *var) {
    int known = cb_map_get(&f->locals, var);
    if (known)
        return known - 1;
    return ObjIsCompoundLiteral(var) && ObjIsLocal(var) ? cb_begin(f, var, 0)
                                                        : -1;
}

// The slot that stands for a struct that owns something, or an array, or -1.
[[cccc::comptime]] int cb_whole(struct CbFn *f, Obj *var) {
    int known = cb_map_get(&f->wholes, var);
    if (known)
        return known - 2;
    Type *leaf = ObjType(var);
    int   slot = -1;
    while (cb_is_array(leaf))
        leaf = TypeBase(leaf);
    if (cb_type_owns(leaf) ||
        (cb_is_array(ObjType(var)) && cb_is_pointer(leaf))) {
        slot                 = cb_slot(f, var);
        f->slot[slot].whole  = true;
        f->slot[slot].fixed  = TypeIsConst(ObjType(var));
        f->slot[slot].global = !ObjIsLocal(var) && !f->slot[slot].fixed;
        cb_stands_for(f, slot);
        int local = cb_local(f, var);
        if (local >= 0)
            f->local[local].slot = slot;
    }
    cb_map_add(&f->wholes, var, slot + 2);
    return slot;
}

// The slot that stands for a local's memory, or -1.
[[cccc::comptime]] int cb_home(struct CbFn *f, Obj *var, Node *at) {
    int slot = cb_whole(f, var), local = -1;
    if (f->holder != CBH_USED && (local = cb_local(f, var)) >= 0) {
        if (f->holder == CBH_OUT)
            f->local[local].out = true;
        else {
            CB_GROW(f, lent, nlent, lent_cap);
            f->lent[f->nlent++] = local;
        }
        local = -1;
    }
    if (slot >= 0 || f->keep)
        local = cb_local(f, var);
    if (local < 0)
        return slot;
    if (slot < 0 && (slot = f->local[local].slot) < 0) {
        slot                 = cb_slot(f, var);
        f->slot[slot].whole  = true;
        f->local[local].slot = slot;
        cb_stands_for(f, slot);
    }
    cb_step(f, CBO_HOME, slot, 0, at);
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

// ---- Elements --------------------------------------------------------------

// The number of an integer variable that may choose an element, or -1.
[[cccc::comptime]] int cb_index_var(struct CbFn *f, Obj *var) {
    int known = cb_map_get(&f->indexes, var);
    if (known)
        return known - 2;
    int   kind = TypeKind(ObjType(var)), number = -1;
    if (ObjIsLocal(var) && !ObjIsCaptured(var) &&
        !TypeIsVolatile(ObjType(var)) && !TypeIsAtomic(ObjType(var)) &&
        (kind == TK_CHAR || kind == TK_SHORT || kind == TK_INT ||
         kind == TK_LONG || kind == TK_ENUM)) {
        CB_GROW(f, index, nindex, index_cap);
        f->index[f->nindex] = (struct CbIndexVar){var};
        number              = f->nindex++;
    }
    cb_map_add(&f->indexes, var, number + 2);
    return number;
}

[[cccc::comptime]] bool cb_constant(Node *n, long *value) {
    while (NodeKind(n) == NK_CAST)
        n = NodeLhs(n);
    *value = NodeKind(n) == NK_NUM ? NodeIntValue(n) : 0;
    return NodeKind(n) == NK_NUM;
}

// Adds `n * scale` to an index.
[[cccc::comptime]] void cb_add_index(struct CbFn *f, struct CbIndex *index,
                                     Node *n, long scale) {
    while (NodeKind(n) == NK_CAST) {
        if (TypeSize(NodeType(n)) < TypeSize(NodeType(NodeLhs(n))) &&
            NodeKind(NodeLhs(n)) != NK_NUM)
            index->some = true;
        n = NodeLhs(n);
    }
    long value = 0;
    int  kind  = NodeKind(n);
    if (cb_constant(n, &value))
        index->by += value * scale;
    else if (kind == NK_ADD || kind == NK_SUB) {
        cb_add_index(f, index, NodeLhs(n), scale);
        cb_add_index(f, index, NodeRhs(n), kind == NK_SUB ? -scale : scale);
    } else if (kind == NK_MUL && cb_constant(NodeRhs(n), &value))
        cb_add_index(f, index, NodeLhs(n), scale * value);
    else if (kind == NK_VAR && index->var < 0 &&
             (index->var = cb_index_var(f, NodeVarObj(n))) >= 0)
        index->scale = scale;
    else
        index->some = true;
}

[[cccc::comptime]] bool cb_is_integer(Type *type) {
    int kind = TypeKind(type);
    return kind == TK_CHAR || kind == TK_SHORT || kind == TK_INT ||
           kind == TK_LONG || kind == TK_ENUM;
}

// Reads `n` as an index variable, or -1, plus `by`. `j--` is `(j = j - 1) + 1`.
[[cccc::comptime]] bool cb_operand(struct CbFn *f, Node *n, int *var, long *by,
                                   bool *weak) {
    *var = -1;
    *by  = 0;
    long value;
    for (;;) {
        int kind = NodeKind(n);
        if (!cb_is_integer(NodeType(n)))
            return false;
        if (cb_constant(n, &value)) {
            *by += value;
            return true;
        }
        if (kind == NK_CAST) {
            Type *from = NodeType(NodeLhs(n));
            if (!cb_is_integer(from) || TypeSize(NodeType(n)) < TypeSize(from))
                return false;
            *weak = *weak ||
                    (TypeIsUnsigned(NodeType(n)) && !TypeIsUnsigned(from));
            n = NodeLhs(n);
        } else if ((kind == NK_ADD || kind == NK_SUB) &&
                   cb_constant(NodeRhs(n), &value)) {
            *by += kind == NK_SUB ? -value : value;
            n = NodeLhs(n);
        } else if (kind == NK_ADD && cb_constant(NodeLhs(n), &value)) {
            *by += value;
            n = NodeRhs(n);
        } else if (kind == NK_ASSIGN && NodeKind(NodeLhs(n)) == NK_VAR)
            n = NodeLhs(n);
        else
            return kind == NK_VAR &&
                   (*var = cb_index_var(f, NodeVarObj(n))) >= 0;
    }
}

// Notes the condition `n` if it compares indexes. Returns its number + 1, or 0.
[[cccc::comptime]] int cb_note_test(struct CbFn *f, Node *n) {
    int           kind = NodeKind(n);
    bool          both = kind == NK_EQ || kind == NK_NE || kind == NK_LT ||
                kind == NK_LE;
    struct CbTest test = {both && kind != NK_EQ ? kind : NK_NE, -1, -1};
    long          x, y = 0;
    if (!cb_operand(f, both ? NodeLhs(n) : n, &test.x, &x, &test.weak) ||
        (both && !cb_operand(f, NodeRhs(n), &test.y, &y, &test.weak)) ||
        test.x == test.y)
        return 0;
    test.by   = y - x;
    test.weak = test.weak || (both && TypeIsUnsigned(NodeType(NodeLhs(n))) &&
                              (x < 0 || y < 0));
    CB_GROW(f, test, ntest, test_cap);
    f->test[f->ntest++] = test;
    return f->ntest;
}

// The pointer or array that a pointer expression counts from.
[[cccc::comptime]] Node *cb_element(struct CbFn *f, Node *n,
                                    struct CbIndex *index) {
    *index      = (struct CbIndex){-1};
    index->size = TypeBase(NodeType(n)) ? TypeSize(TypeBase(NodeType(n))) : 0;
    for (;; n = NodeLhs(n)) {
        n        = cb_uncast(n);
        int kind = NodeKind(n);
        if ((kind != NK_ADD && kind != NK_SUB) || !cb_is_pointer(NodeType(n)))
            break;
        index->given = true;
        cb_add_index(f, index, NodeRhs(n), kind == NK_SUB ? -1 : 1);
    }
    if (index->some)
        index->var = -1;
    return n;
}

[[cccc::comptime]] bool cb_same_index(struct CbIndex *a, struct CbIndex *b) {
    return a->some || b->some ? a->some && b->some
                              : a->var == b->var && a->by == b->by &&
                                    (a->var < 0 || a->scale == b->scale);
}

// `*p` and the pointer expression `p` name the same place.
[[cccc::comptime]] bool cb_same_place(struct CbFn *f, Node *a, Node *b) {
    for (;; a = NodeLhs(a), b = NodeLhs(b)) {
        a = cb_uncast(a);
        b = cb_uncast(b);
        if (NodeKind(a) == NK_ADD || NodeKind(a) == NK_SUB ||
            NodeKind(a) == NK_DEREF) {
            bool deref = NodeKind(a) == NK_DEREF;
            if (NodeKind(b) == NK_VAR || NodeKind(b) == NK_MEMBER)
                return false;
            struct CbIndex x, y;
            a = cb_element(f, deref ? NodeLhs(a) : a, &x);
            b = cb_element(f, NodeKind(b) == NK_DEREF ? NodeLhs(b) : b, &y);
            return cb_same_index(&x, &y) && cb_same_place(f, a, b);
        }
        if (NodeKind(a) != NodeKind(b))
            return false;
        if (NodeKind(a) == NK_VAR)
            return NodeVarObj(a) == NodeVarObj(b);
        if (NodeMember(a) != NodeMember(b))
            return false;
    }
}

// The variable a path of members, `*` and elements starts from, or NULL for
// another expression.
[[cccc::comptime]] Obj *cb_place_root(struct CbFn *f, Node *n) {
    for (;;) {
        n        = cb_uncast(n);
        int kind = NodeKind(n);
        if (kind == NK_VAR)
            return ObjIsFunction(NodeVarObj(n)) ? 0 : NodeVarObj(n);
        struct CbIndex index;
        if (kind == NK_DEREF || ((kind == NK_ADD || kind == NK_SUB) &&
                                 cb_is_pointer(NodeType(n))))
            n = cb_element(f, kind == NK_DEREF ? NodeLhs(n) : n, &index);
        else if (kind == NK_MEMBER)
            n = NodeLhs(n);
        else
            return 0;
    }
}

[[cccc::comptime]] Member *cb_last(Node *n) {
    n = cb_uncast(n);
    return NodeKind(n) == NK_MEMBER ? NodeMember(n) : 0;
}

[[cccc::comptime]] int cb_place(struct CbFn *f, Node *n);
[[cccc::comptime]] int cb_part(struct CbFn *f, Node *n, bool any);

// The slot of the pointer, or the struct or array, that holds the lvalue `n`,
// or what the pointer expression `n` counts from.
[[cccc::comptime]] int cb_base(struct CbFn *f, Node *n) {
    n        = cb_uncast(n);
    int kind = NodeKind(n);
    if (kind == NK_VAR)
        return cb_whole(f, NodeVarObj(n));
    Node *from;
    if (kind == NK_MEMBER)
        from = cb_uncast(NodeLhs(n));
    else {
        struct CbIndex index;
        from = cb_element(f, kind == NK_DEREF ? NodeLhs(n) : n, &index);
        if (!cb_is_array(NodeType(from)))
            return NodeKind(from) == NK_VAR
                       ? cb_variable(f, NodeVarObj(from))
                       : cb_place(f, from);
    }
    if (NodeKind(from) == NK_VAR)
        return cb_whole(f, NodeVarObj(from));
    int part = cb_part(f, from, false);
    return part >= 0 ? part : cb_base(f, from);
}

// Notes the index variables on the path of a slot, and the element it is.
[[cccc::comptime]] void cb_note_indexes(struct CbFn *f, int slot, Node *n) {
    bool first = true;
    for (;; first = false) {
        n        = cb_uncast(n);
        int kind = NodeKind(n);
        if (kind == NK_VAR)
            return;
        if (kind == NK_MEMBER) {
            n = NodeLhs(n);
            continue;
        }
        struct CbIndex index;
        n = cb_element(f, kind == NK_DEREF ? NodeLhs(n) : n, &index);
        if (first) {
            f->slot[slot].element = true;
            f->slot[slot].index   = index;
        }
        if (index.some)
            f->slot[slot].loose_index = true;
        if (index.given)
            f->slot[slot].indexed = true;
        if (index.var < 0)
            continue;
        f->index[index.var].used = true;
        CB_GROW(f, use, nuse, use_cap);
        f->use[f->nuse++] = (struct CbStep){CBO_NOP, index.var, slot};
    }
}

// The slot of a struct or array inside another, or of an element, by its
// lvalue or address. -1 if it owns nothing, unless `any`, or is not followed.
[[cccc::comptime]] int cb_part(struct CbFn *f, Node *n, bool any) {
    n          = cb_uncast(n);
    int   kind = NodeKind(n);
    Type *type = NodeType(n);
    if (kind == NK_DEREF || kind == NK_ADD || kind == NK_SUB) {
        struct CbIndex index;
        cb_element(f, kind == NK_DEREF ? NodeLhs(n) : n, &index);
        if (!index.given)
            return -1;
        if (kind != NK_DEREF)
            type = TypeBase(type);
    } else if (kind != NK_MEMBER)
        return -1;
    Obj *root = any || cb_type_owns(type) ? cb_place_root(f, n) : 0;
    if (!root)
        return -1;
    Member *last = cb_last(n);
    for (int i = 0; i < f->npart; i++) {
        struct CbSlot *s = &f->slot[f->part[i]];
        if (s->start == root && s->last == last && cb_same_place(f, s->path, n))
            return f->part[i];
    }
    if ((f->copying ? f->ncopied_part : f->npart - f->ncopied_part) >=
        CB_MAX_PLACES)
        return -1;
    int base = cb_base(f, n);
    if (base < 0)
        return -1;
    f->ncopied_part += f->copying;
    int slot           = cb_slot(f, 0);
    f->slot[slot].part = true;
    f->slot[slot].path = n;
    f->slot[slot].start = root;
    f->slot[slot].last  = last;
    f->slot[slot].base = base;
    cb_stands_for(f, slot);
    cb_note_indexes(f, slot, n);
    CB_GROW(f, part, npart, part_cap);
    f->part[f->npart++] = slot;
    return slot;
}

// Takes the address of a part, if `n` is one. What holds it is already known.
[[cccc::comptime]] int cb_enter_part(struct CbFn *f, Node *n, bool any) {
    int part = cb_part(f, n, any);
    if (part >= 0)
        cb_step(f, CBO_PART, part, f->slot[part].base, n);
    return part;
}

// A copy of a slot that the next use of "some element" would change.
[[cccc::comptime]] int cb_settled(struct CbFn *f, int slot, Node *n) {
    if (!f->slot[slot].loose_index)
        return slot;
    int temp = cb_temp(f);
    cb_step(f, CBO_COPY, temp, slot, n);
    f->slot[temp].copy = slot + 1;
    return temp;
}

[[cccc::comptime]] bool cb_marked(Node *n, const char *mark) {
    n = cb_uncast(n);
    return ParamHasAttr(NodeType(n), mark) ||
           (NodeKind(n) == NK_MEMBER && NodeMember(n) &&
            MemberHasAttr(NodeMember(n), mark));
}

// Whether `n` is a member of a variable, of one of its members and so on.
[[cccc::comptime]] bool cb_plain(Node *n) {
    for (;;) {
        n = cb_uncast(n);
        if (NodeKind(n) == NK_VAR)
            return !TypeIsVolatile(NodeType(n)) && !TypeIsAtomic(NodeType(n)) &&
                   !ObjIsCaptured(NodeVarObj(n));
        if (NodeKind(n) != NK_MEMBER ||
            TypeKind(NodeType(NodeLhs(n))) != TK_STRUCT)
            return false;
        n = NodeLhs(n);
    }
}

[[cccc::comptime]] bool cb_in_union(Node *n) {
    for (;; n = NodeLhs(n)) {
        n        = cb_uncast(n);
        int kind = NodeKind(n);
        if (kind == NK_MEMBER && TypeKind(NodeType(NodeLhs(n))) == TK_UNION)
            return true;
        if (kind != NK_MEMBER && kind != NK_DEREF && kind != NK_ADD &&
            kind != NK_SUB)
            return false;
    }
}

// Lists the members that lead to a place: in `s->next->text`, `text` and `next`.
[[cccc::comptime]] void cb_note_path(struct CbSlot *s) {
    bool stored = true; // the pointer at `n` is read from memory
    int  count  = 0;
    for (Node *n = s->path;; n = NodeLhs(n)) {
        n        = cb_uncast(n);
        int kind = NodeKind(n);
        if (kind == NK_VAR)
            break;
        if (kind == NK_MEMBER) {
            if (count == CB_MAX_PATH || !NodeMember(n) ||
                TypeKind(NodeType(NodeLhs(n))) == TK_UNION)
                return;
            if (stored)
                s->via[count++] = NodeMember(n);
            stored = false;
        } else if (kind == NK_DEREF && !stored) {
            n = cb_uncast(NodeLhs(n));
            while ((NodeKind(n) == NK_ADD || NodeKind(n) == NK_SUB))
                n = cb_uncast(NodeLhs(n));
            stored = true;
            // The loop goes on to what is under this.
            if (NodeKind(n) == NK_VAR)
                break;
            if (NodeKind(n) != NK_MEMBER || count == CB_MAX_PATH ||
                TypeKind(NodeType(NodeLhs(n))) == TK_UNION)
                return;
            s->via[count++] = NodeMember(n);
            stored          = false;
        } else
            return;
    }
    s->nvia = count;
}

[[cccc::comptime]] int cb_place(struct CbFn *f, Node *n) {
    Type *type = NodeType(n);
    if (!cb_is_pointer(type) || TypeKind(TypeBase(type)) == TK_FUNC ||
        TypeIsVolatile(type) || TypeIsAtomic(type))
        return -1;
    Obj *root = cb_place_root(f, n);
    if (!root)
        return -1;
    Member *last = cb_last(n);
    for (int i = 0; i < f->nplace; i++) {
        struct CbSlot *s = &f->slot[f->place[i]];
        if (s->start == root && s->last == last && cb_same_place(f, s->path, n))
            return f->place[i];
    }
    if ((f->copying ? f->ncopied : f->nplace - f->ncopied) >= CB_MAX_PLACES)
        return -1;
    f->ncopied += f->copying;
    int from           = cb_variable(f, root);
    int base           = cb_base(f, n);
    int slot           = cb_add_place(f, cb_slot(f, 0));
    f->slot[slot].path = n;
    f->slot[slot].start = root;
    f->slot[slot].last  = last;
    f->slot[slot].root = from;
    f->slot[slot].base = base;
    f->slot[slot].owned    = cb_marked(n, "owned");
    f->slot[slot].nullable = cb_marked(n, "nullable");
    cb_stands_for(f, slot);
    cb_note_indexes(f, slot, n);
    cb_note_path(&f->slot[slot]);
    f->slot[slot].overlaps = cb_in_union(n);
    if (from >= 0) {
        f->slot[slot].next   = f->slot[from].places;
        f->slot[from].places = slot;
    }
    int local = cb_local(f, root);
    if (local >= 0) {
        f->slot[slot].plain    = cb_plain(n);
        f->slot[slot].beside   = f->local[local].places;
        f->local[local].places = slot;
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
[[cccc::comptime]] int cb_sum(struct CbFn *f, Node *n);

// Runs what finding an lvalue takes, and returns the slot it is, or -1.
[[cccc::comptime]] int cb_lvalue(struct CbFn *f, Node *n) {
    int kind = NodeKind(n);
    if (kind == NK_VAR)
        return ObjIsFunction(NodeVarObj(n)) ? -1 : cb_variable(f, NodeVarObj(n));
    if (kind == NK_MEMBER) {
        cb_lvalue(f, NodeLhs(n));
        cb_enter_part(f, n, false);
        return cb_place(f, n);
    }
    if (kind == NK_DEREF) {
        Node *target = f->nalias ? cb_alias(f, NodeLhs(n)) : 0;
        if (target)
            return cb_lvalue(f, target);
        Node *address = cb_uncast(NodeLhs(n));
        kind          = NodeKind(address);
        bool keep     = f->keep;
        int  holder   = f->holder;
        f->keep       = false;
        f->holder     = CBH_USED;
        int from      = kind == NK_ADD || kind == NK_SUB ? cb_sum(f, address)
                                                         : cb_value(f, address);
        f->keep       = keep;
        f->holder     = holder;
        if (from >= 0)
            cb_step(f, CBO_DEREF, from, 0, n);
        f->through = from;
        cb_enter_part(f, n, false);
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
    if (kind == NK_MEMBER) {
        if (f->holder != CBH_USED && cb_is_pointer(NodeType(n)) &&
            NodeMember(n) && !cb_map_get(&f->taken, NodeMember(n)))
            cb_map_add(&f->taken, NodeMember(n), 1);
        int from = cb_address(f, NodeLhs(n)), part = cb_enter_part(f, n, false);
        return part >= 0 ? cb_settled(f, part, n) : from;
    }
    if (kind == NK_VAR)
        return ObjIsFunction(NodeVarObj(n)) ? CBX_OTHER
                                            : cb_home(f, NodeVarObj(n), n);
    return cb_value(f, n);
}

[[cccc::comptime]] void cb_take_address(struct CbFn *f, Node *n) {
    n = cb_uncast(n);
    if (NodeKind(n) != NK_VAR || ObjIsFunction(NodeVarObj(n)))
        return;
    int slot = cb_variable(f, NodeVarObj(n));
    if (slot >= 0)
        f->slot[slot].lost = true;
    int index = cb_index_var(f, NodeVarObj(n));
    if (index >= 0)
        f->index[index].lost = true;
}

// ---- Expressions -----------------------------------------------------------

[[cccc::comptime]] bool cb_is_struct(Type *type) {
    return type &&
           (TypeKind(type) == TK_STRUCT || TypeKind(type) == TK_UNION);
}

// Whether code marked @borrowed, and not @unsafe, has `n`.
[[cccc::comptime]] bool cb_proven(struct CbFn *f, Node *n) {
    return (f->strict || NodeRegion(n, "borrowed")) && !NodeRegion(n, "unsafe");
}

// Whether the lvalue `n` is in memory that may outlive this call.
[[cccc::comptime]] bool cb_outlives(Node *n) {
    for (;;) {
        n        = cb_uncast(n);
        int kind = NodeKind(n);
        if (kind == NK_VAR)
            return !ObjIsLocal(NodeVarObj(n));
        if (kind == NK_DEREF) {
            n = cb_uncast(NodeLhs(n));
            while (NodeKind(n) == NK_ADD || NodeKind(n) == NK_SUB)
                n = cb_uncast(NodeLhs(n));
            if (!cb_is_array(NodeType(n)))
                return true;
        } else if (kind == NK_MEMBER)
            n = NodeLhs(n);
        else
            return true;
    }
}

// Remembers that `value` was stored in the place `slot`, or -1, whatever calls
// may do to it. `through` is the slot that leads there, or -1.
[[cccc::comptime]] void cb_keep(struct CbFn *f, int slot, int value,
                                int through, int op, Node *n) {
    int shadow = slot >= 0 ? f->slot[slot].kept : 0;
    if (!shadow) {
        shadow      = cb_slot(f, 0);
        int home    = cb_slot(f, 0);
        f->slot[shadow].shadow = f->slot[home].shadow = true;
        f->slot[home].home     = true;
        f->nshadow++;
        if (slot >= 0)
            f->slot[slot].kept = shadow;
    }
    cb_step(f, op, shadow, value, n)->c = through;
}

// ---- Structs ---------------------------------------------------------------

// Notes the @owned members of a struct type, and of those inside it.
[[cccc::comptime]] void cb_note_owned(struct CbFn *f, Type *type) {
    int count = cb_is_struct(type) ? StructMemberCount(type) : 0;
    for (int i = 0; i < count; i++) {
        Member *m = StructMemberAt(type, i);
        if (cb_is_pointer(MemberType(m)) && !cb_map_get(&f->named, m) &&
            (MemberHasAttr(m, "owned") ||
             ParamHasAttr(MemberType(m), "owned")))
            cb_map_add(&f->named, m, 1);
        cb_note_owned(f, MemberType(m));
    }
}

// Whether the call `n` frees argument `i`, or takes it.
[[cccc::comptime]] bool cb_takes(Node *n, int i) {
    const struct CbLibc *row =
        cb_libc(NodeKind(n) == NK_FUNCALL ? cb_callee(n) : 0);
    if (row)
        return !i && row->args[0] == 'f' && row->result != 'r';
    return cb_param_has(cb_function_type(n), i, "owned");
}

// Notes the pointer members that `n` names, and what is in the structs that it
// frees.
[[cccc::comptime]] void cb_note_named(struct CbFn *f, Node *n) {
    int kind = NodeKind(n);
    for (int i = 0; (kind == NK_FUNCALL || kind == NK_BLOCK_CALL) &&
                    i < CallArgCount(n);
         i++) {
        Type *type = NodeType(cb_uncast(CallArgAt(n, i)));
        if (TypeBase(type) && cb_is_struct(TypeBase(type)) && cb_takes(n, i))
            cb_note_owned(f, TypeBase(type));
    }
    if (NodeKind(n) == NK_MEMBER && cb_is_pointer(NodeType(n)) &&
        NodeMember(n) && !cb_map_get(&f->named, NodeMember(n)))
        cb_map_add(&f->named, NodeMember(n), 1);
    CB_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        if (kid[i])
            cb_note_named(f, kid[i]);
}

// Notes every pointer member of the struct a function returns, which leave it
// unnamed.
[[cccc::comptime]] void cb_note_returned(struct CbFn *f, Type *type) {
    int count = cb_is_struct(type) ? StructMemberCount(type) : 0;
    for (int i = 0; i < count; i++) {
        Member *m = StructMemberAt(type, i);
        if (cb_is_pointer(MemberType(m)) && !cb_map_get(&f->named, m))
            cb_map_add(&f->named, m, 1);
        cb_note_returned(f, MemberType(m));
    }
}

// Whether a struct of this type has a pointer member that is followed.
[[cccc::comptime]] bool cb_shares(struct CbFn *f, Type *type) {
    int count = StructMemberCount(type);
    if (count <= 0)
        return false;
    const void *key    = StructMemberAt(type, 0);
    int         answer = cb_map_get(&f->shares, key);
    if (answer)
        return answer == 2;
    if (!f->noted) {
        f->noted = true;
        cb_note_named(f, FnBody(f->fn));
        cb_note_returned(f, TypeReturnType(ObjType(f->fn)));
    }
    bool shares = false;
    for (int i = 0; i < count && !shares; i++) {
        Member *m = StructMemberAt(type, i);
        shares    = cb_is_struct(MemberType(m)) ? cb_shares(f, MemberType(m))
                                                : cb_map_get(&f->named, m) != 0;
    }
    cb_map_add(&f->shares, key, shares ? 2 : 1);
    return shares;
}

// Appends the followed pointers in the struct `n`, of `type`, to `field`, in an
// order that only depends on the type, and takes the address of what they are
// in.
[[cccc::comptime]] int cb_fields(struct CbFn *f, Type *type, Node *n,
                                 Node **field, int found) {
    if (!cb_shares(f, type))
        return found;
    int count = StructMemberCount(type);
    for (int i = 0; i < count && found < CB_MAX_FIELDS; i++) {
        Member     *m    = StructMemberAt(type, i);
        Type       *of   = MemberType(m);
        const char *name = MemberName(m);
        bool        in   = cb_is_struct(of);
        if (in ? !cb_shares(f, of) : !cb_map_get(&f->named, m))
            continue;
        // The members of one without a name are found from outside it.
        Node *inner = name && *name ? MakeMember(n, name) : n;
        if (!in) {
            field[found++] = inner;
            continue;
        }
        if (inner != n && cb_place_root(f, inner))
            cb_enter_part(f, inner, false);
        found = cb_fields(f, of, inner, field, found);
    }
    return found;
}

// The struct lvalue `n` is read as a whole, for something that is not followed.
[[cccc::comptime]] void cb_spend(struct CbFn *f, Node *n) {
    Obj *root = cb_plain(n) ? cb_place_root(f, n) : 0;
    cb_step(f, CBO_SPENT, root ? cb_local(f, root) : -1, 0, n);
}

// Copies what the pointers in the struct lvalue `n` hold to temporaries.
[[cccc::comptime]] int cb_read_fields(struct CbFn *f, Node *n, int *value,
                                      Node *at) {
    Node *field[CB_MAX_FIELDS];
    bool  copying = f->copying;
    f->copying    = true;
    int count     = cb_fields(f, NodeType(n), n, field, 0);
    for (int i = 0; i < count; i++) {
        int slot = cb_place(f, field[i]);
        value[i] = CBX_OTHER;
        if (slot < 0)
            continue;
        cb_step(f, CBO_KNOW, slot, 0, at)->c = f->slot[slot].known;
        value[i]                             = cb_temp(f);
        cb_step(f, CBO_COPY, value[i], slot, at);
        f->slot[value[i]].copy = slot + 1;
    }
    f->copying = copying;
    if (count == CB_MAX_FIELDS)
        cb_spend(f, n);
    return count;
}

// Runs the struct expression `n`, and fills `value` with what holds its
// pointers. Returns how many there are, or 0 if they are not known.
[[cccc::comptime]] int cb_struct_value(struct CbFn *f, Node *n, int *value) {
    n        = cb_uncast(n);
    int kind = NodeKind(n);
    if (!cb_shares(f, NodeType(n))) {
        cb_value(f, n);
        return 0;
    }
    if (kind == NK_COMMA) {
        cb_value(f, NodeLhs(n));
        return cb_struct_value(f, NodeRhs(n), value);
    }
    if (kind == NK_COND) {
        int shared[CB_MAX_FIELDS], count = 0;
        for (int i = 0; i < CB_MAX_FIELDS; i++)
            shared[i] = -1;
        int yes = cb_block(f), no = cb_block(f), after = cb_block(f);
        int first = f->depth;
        // Both arms fill the same temporaries.
        for (int i = 0; i < CB_MAX_FIELDS; i++)
            shared[i] = cb_temp(f);
        cb_cond(f, NodeCond(n), yes, no);
        for (int arm = 0; arm < 2; arm++) {
            cb_enter(f, arm ? no : yes);
            int depth = f->depth, loose = f->nloose, from[CB_MAX_FIELDS];
            int got = cb_struct_value(f, arm ? NodeElse(n) : NodeThen(n), from);
            for (int i = 0; i < CB_MAX_FIELDS; i++)
                cb_put(f, shared[i], i < got ? from[i] : CBX_OTHER, n);
            cb_settle(f, depth, loose, n);
            f->depth  = depth;
            f->nloose = loose;
            count     = got > count ? got : count;
            cb_edge(f, f->at, after);
        }
        cb_enter(f, after);
        f->depth = first + count;
        for (int i = 0; i < count; i++)
            value[i] = shared[i];
        return count;
    }
    if (kind == NK_VAR || kind == NK_MEMBER || kind == NK_DEREF) {
        f->through = CBX_OTHER;
        cb_lvalue(f, n);
        return cb_read_fields(f, n, value, n);
    }
    f->nmade = 0;
    cb_value(f, n);
    if (kind == NK_FUNCALL || kind == NK_BLOCK_CALL) {
        for (int i = 0; i < f->nmade; i++)
            value[i] = f->made[i];
        return f->nmade;
    }
    if (kind == NK_ASSIGN)
        n = cb_uncast(NodeLhs(n));
    kind = NodeKind(n);
    return kind == NK_VAR || kind == NK_MEMBER || kind == NK_DEREF
               ? cb_read_fields(f, n, value, n)
               : 0;
}

// What the member `n` is read from when that is a value, such as `f()` in
// `f().v.data`, or NULL.
[[cccc::comptime]] Node *cb_read_from(Node *n) {
    while (NodeKind(n) == NK_MEMBER)
        n = cb_uncast(NodeLhs(n));
    int kind = NodeKind(n);
    return kind == NK_VAR || kind == NK_DEREF || !cb_is_struct(NodeType(n)) ? 0
                                                                           : n;
}

// Reads the pointer member `n` of the struct value `whole`.
[[cccc::comptime]] int cb_member_of(struct CbFn *f, Node *n, Node *whole) {
    Node *field[CB_MAX_FIELDS];
    int   value[CB_MAX_FIELDS];
    int   count = cb_struct_value(f, whole, value);
    int   found = count ? cb_fields(f, NodeType(whole), whole, field, 0) : 0;
    for (int i = 0; i < found && i < count; i++) {
        Node *a = n, *b = field[i];
        while (NodeKind(a) == NK_MEMBER && NodeKind(b) == NK_MEMBER &&
               NodeMember(a) == NodeMember(b)) {
            a = cb_uncast(NodeLhs(a));
            b = cb_uncast(NodeLhs(b));
        }
        if (NodeKind(a) != NK_MEMBER && NodeKind(b) != NK_MEMBER)
            return value[i];
    }
    return CBX_OTHER;
}

// The memory that `value` was read from still holds it once it is stored
// elsewhere: reads it again before the store makes it unknown.
[[cccc::comptime]] int cb_reread(struct CbFn *f, int value, Node *n) {
    int from = cb_read_slot(f, value);
    if (from < 0 || !f->slot[from].place)
        return -1;
    int start = f->slot[from].base;
    while (start >= 0 && f->slot[start].part)
        start = f->slot[start].base;
    // A pointer read from memory may be what is stored to.
    if (start < 0 || f->slot[start].place)
        return -1;
    int temp = cb_temp(f);
    cb_step(f, CBO_COPY, temp, from, n);
    return temp;
}

[[cccc::comptime]] void cb_put_back(struct CbFn *f, int value, int temp,
                                    Node *n) {
    if (temp >= 0)
        cb_step(f, CBO_COPY, cb_read_slot(f, value), temp, n);
}

// Stores a struct in the lvalue `to`: `value` is what its `count` pointers
// hold, if that is known. `through` is the slot that leads there, or -1.
[[cccc::comptime]] void cb_write_fields(struct CbFn *f, Node *to, int *value,
                                        int count, int through, Node *n) {
    Node *field[CB_MAX_FIELDS];
    int   slot[CB_MAX_FIELDS];
    bool  copying = f->copying;
    f->copying    = true;
    count         = count ? cb_fields(f, NodeType(to), to, field, 0) : 0;
    for (int i = 0; i < count; i++)
        slot[i] = cb_place(f, field[i]);
    f->copying    = copying;
    bool followed = (cb_proven(f, n) ||
                     (f->promises && !NodeRegion(n, "unsafe"))) &&
                    cb_outlives(to);
    for (int i = 0; i < count; i++) {
        if (followed && (slot[i] >= 0 || value[i] >= 0))
            cb_keep(f, slot[i], value[i], through, CBO_KEEPALL, n);
        else if (slot[i] >= 0 && f->slot[slot[i]].kept)
            cb_keep(f, slot[i], CBX_OTHER, through, CBO_KEEP, n);
        if (slot[i] >= 0)
            cb_step(f, CBO_EMPTY, slot[i], 0, n);
    }
    int again[CB_MAX_FIELDS];
    for (int i = 0; i < count; i++)
        again[i] = cb_reread(f, value[i], n);
    // What the struct held is told of before it is gone.
    for (int i = 0; i < count; i++)
        if (slot[i] >= 0 && f->slot[slot[i]].owned)
            cb_step(f, CBO_SET, slot[i], CBV_NULL, n);
    for (int i = 0; i < count; i++)
        if (value[i] >= 0 && (slot[i] < 0 || cb_outlives(to)))
            cb_step(f, CBO_STORE, value[i],
                    slot[i] < 0 ? CBM_BLUR : CBM_SHARE, n);
    Obj *root = cb_place_root(f, to);
    cb_step(f, CBO_WIPE, root ? cb_local(f, root) : -1, cb_plain(to), to);
    for (int i = 0; i < count; i++)
        if (slot[i] >= 0)
            cb_put(f, slot[i], value[i], n);
    for (int i = 0; i < count; i++)
        cb_put_back(f, value[i], again[i], n);
}

[[cccc::comptime]] int cb_assign_struct(struct CbFn *f, Node *n) {
    int  value[CB_MAX_FIELDS];
    bool keep   = f->keep;
    int  holder = f->holder;
    f->keep     = false;
    f->holder   = CBH_OUT;
    int count   = cb_struct_value(f, NodeRhs(n), value);
    f->through  = CBX_OTHER;
    cb_lvalue(f, NodeLhs(n));
    int through = f->through;
    f->keep     = keep;
    f->holder   = holder;
    cb_write_fields(f, cb_uncast(NodeLhs(n)), value, count, through, n);
    return CBX_OTHER;
}

// The struct that a pointer argument of a call leads to, or NULL.
[[cccc::comptime]] Node *cb_led_to(Node *arg) {
    arg = cb_uncast(arg);
    if (NodeKind(arg) == NK_ADDR)
        arg = cb_uncast(NodeLhs(arg));
    else if (cb_is_pointer(NodeType(arg)) &&
             cb_is_struct(TypeBase(NodeType(arg))))
        arg = MakeUnary(NK_DEREF, arg);
    int kind = NodeKind(arg);
    return cb_is_struct(NodeType(arg)) &&
                   (kind == NK_VAR || kind == NK_MEMBER || kind == NK_DEREF)
               ? arg
               : 0;
}

// Whether a call of `fn` copies one whole struct to another.
[[cccc::comptime]] bool cb_copies(struct CbFn *f, Obj *fn, Node *n) {
    if (!fn || CallArgCount(n) != 3 ||
        (strcmp(ObjName(fn), "memcpy") && strcmp(ObjName(fn), "memmove") &&
         strcmp(ObjName(fn), "__builtin_memcpy")))
        return false;
    long  size = 0;
    Node *to = cb_led_to(CallArgAt(n, 0)), *from = cb_led_to(CallArgAt(n, 1));
    return to && from && cb_constant(CallArgAt(n, 2), &size) &&
           size == TypeSize(NodeType(to)) &&
           StructMemberCount(NodeType(to)) > 0 &&
           StructMemberCount(NodeType(from)) > 0 &&
           StructMemberAt(NodeType(to), 0) ==
               StructMemberAt(NodeType(from), 0) &&
           cb_shares(f, NodeType(to));
}

// Index variable `index` is set to `value`.
[[cccc::comptime]] void cb_index_set(struct CbFn *f, int index, Node *value,
                                     Node *at) {
    int  from;
    long by;
    bool weak  = false;
    bool known = cb_operand(f, value, &from, &by, &weak) && by == (int)by;
    cb_step(f, CBO_INDEX, index, known ? from + 2 : 0, at)->c = known ? by : 0;
}

[[cccc::comptime]] int cb_assign(struct CbFn *f, Node *n) {
    Node *lhs = NodeLhs(n), *rhs = NodeRhs(n);
    Node *from = cb_uncast(rhs);
    if (NodeKind(from) == NK_ADDR && NodeIsRmwAddress(from)) {
        int holder = f->holder;
        f->holder  = CBH_USED;
        cb_address(f, NodeLhs(from));
        f->holder = holder;
        cb_add_alias(f, NodeVarObj(lhs), NodeLhs(from));
        return CBX_OTHER;
    }
    if (cb_is_struct(NodeType(lhs)))
        return cb_assign_struct(f, n);
    Node *to     = cb_uncast(lhs);
    Obj  *moving = f->moving;
    if (NodeKind(to) == NK_DEREF && f->nalias && cb_alias(f, NodeLhs(to)))
        to = cb_uncast(cb_alias(f, NodeLhs(to)));
    f->moving = NodeKind(to) == NK_VAR ? NodeVarObj(to) : 0;
    bool keep = f->keep;
    f->keep   = cb_is_pointer(NodeType(lhs));
    int holder = f->holder;
    f->holder  = CBH_OUT;
    int value  = cb_value(f, rhs);
    f->moving = moving;
    f->keep   = false;
    f->through = CBX_OTHER;
    int slot   = cb_lvalue(f, lhs), through = f->through;
    f->keep    = keep;
    f->holder  = holder;
    if (NodeKind(to) == NK_VAR && !cb_is_pointer(NodeType(to))) {
        int index = cb_index_var(f, NodeVarObj(to));
        if (index >= 0)
            cb_index_set(f, index, rhs, n);
    }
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
        cb_step(f, CBO_STORE, value,
                !cb_marked(lhs, "owned") ? CBM_PLAIN
                : slot < 0               ? CBM_BLUR
                                         : CBM_OWNED,
                n)
            ->c = slot + 1;
    bool followed = cb_proven(f, n) ||
                    (f->promises && !NodeRegion(n, "unsafe"));
    if (pointer && followed && (slot >= 0 || value >= 0) && cb_outlives(to))
        cb_keep(f, slot, value, through, CBO_KEEP, n);
    else if (slot >= 0 && f->slot[slot].kept)
        cb_keep(f, slot, CBX_OTHER, through, CBO_KEEP, n);
    if (slot >= 0)
        cb_step(f, CBO_EMPTY, slot, 0, n);
    // A store that others may see changes what every other place holds.
    int again = -1;
    if (pointer && (slot >= 0 || NodeKind(lhs) != NK_VAR)) {
        again = cb_reread(f, value, n);
        cb_step(f, CBO_LOSEALL, 0, slot + 1, n);
    }
    if (slot >= 0)
        cb_put(f, slot, value, n);
    cb_put_back(f, value, again, n);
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

// Whether a libc call may write a pointer, or a struct's members, through this
// argument.
[[cccc::comptime]] bool cb_fills(Type *type, int i, Node *arg) {
    if (!type)
        return false;
    if (i < TypeParamCount(type)) {
        Type *param = TypeParamAt(type, i);
        if (TypeKind(param) != TK_PTR || TypeIsConst(TypeBase(param)))
            return false;
    }
    Type *from = NodeType(cb_uncast(arg));
    return from && TypeBase(from) &&
           (cb_is_struct(TypeBase(from)) || cb_is_pointer(TypeBase(from)));
}

// The arguments of `@from` on this result, of `fn` if that is known: their
// number, or -1 without the mark, and each of them. A struct result has the
// mark on the function.
[[cccc::comptime]] int cb_from_count(Type *result, Obj *fn) {
    if (!cb_is_struct(result))
        return ParamAttrArgCount(result, "from");
    return fn ? FnAttrArgCount(fn, "from") : -1;
}
[[cccc::comptime]] int cb_from_param(Type *result, Obj *fn, int k) {
    return NodeParamIndex(cb_uncast(cb_is_struct(result)
                                        ? FnAttrArg(fn, "from", k)
                                        : ParamAttrArg(result, "from", k)));
}

// Whether `@from` on this result names parameter `i`.
[[cccc::comptime]] bool cb_says_from(Type *result, Obj *fn, int i) {
    int count = cb_from_count(result, fn);
    for (int k = 0; k < count; k++)
        if (cb_from_param(result, fn, k) == i)
            return true;
    return false;
}

// Whether an object of this type holds no pointer.
[[cccc::comptime]] bool cb_leads_nowhere(Type *type) {
    while (cb_is_array(type))
        type = TypeBase(type);
    int kind = TypeKind(type), count = 0;
    if (kind == TK_STRUCT || kind == TK_UNION) {
        count = StructMemberCount(type);
        if (count <= 0)
            return false;
    }
    for (int i = 0; i < count; i++)
        if (!cb_leads_nowhere(MemberType(StructMemberAt(type, i))))
            return false;
    return kind != TK_PTR && kind != TK_VOID && kind != TK_FUNC &&
           kind != TK_BLOCK;
}

// Whether a result of type `to` may point into, or be reached from, what an
// argument of type `from` points to.
[[cccc::comptime]] bool cb_may_reach(Type *from, Type *to) {
    return !TypeBase(from) || !cb_leads_nowhere(TypeBase(from)) ||
           TypeKind(TypeBase(from)) == TK_CHAR ||
           cb_type_has(TypeBase(from), TypeBase(to));
}

// Reports an argument of `@from` that is no pointer parameter.
[[cccc::comptime]] void cb_check_names(Type *type, Obj *fn, Node *at) {
    Type *result = TypeReturnType(type);
    int   count  = cb_from_count(result, fn);
    for (int k = 0; k < count; k++) {
        int i = cb_from_param(result, fn, k);
        if (i >= 0 && i < TypeParamCount(type) &&
            (cb_is_pointer(TypeParamAt(type, i)) ||
             cb_is_array(TypeParamAt(type, i))))
            continue;
        cb_report(at, "@from takes %s", "the names of pointer parameters");
        return;
    }
}

// Ties the result in `slot`, block `id`, to what the arguments in `value` hold.
// An argument left out is CBX_OTHER.
[[cccc::comptime]] void cb_tie(struct CbFn *f, int id, int kind, int *value,
                               int count, Node *n) {
    bool tied = false;
    for (int i = 0; i < count; i++)
        if (value[i] >= 0) {
            cb_step(f, CBO_TIE, cb_read_slot(f, value[i]), value[i], n)->c = id;
            tied = true;
        }
    if (!tied)
        return;
    f->origin[id] = f->origin[id + 1] = kind;
    f->nresult++;
}

// Makes a block for each pointer in the struct that the call `n` returned. The
// arguments, in `value`, are tied to them as `kind` says.
[[cccc::comptime]] void cb_make_fields(struct CbFn *f, Node *n, int kind,
                                       int *value, int count) {
    Node *field[CB_MAX_FIELDS];
    int   made[CB_MAX_FIELDS];
    int   total = cb_fields(f, NodeType(n), n, field, 0);
    int  *into  = __builtin_alloca((count + 1) * sizeof(int));
    for (int i = 0; i < total; i++) {
        Type *type = NodeType(field[i]);
        made[i]    = CBX_OTHER;
        // An owner is the caller's now, and made of nothing it had.
        if (TypeKind(TypeBase(type)) == TK_FUNC || cb_marked(field[i], "owned"))
            continue;
        int id  = cb_object(f);
        made[i] = cb_temp(f);
        cb_step(f, CBO_EXTERN, made[i],
                cb_marked(field[i], "nullable") ? CBE_MAYBE : CBE_UNTOLD, n)
            ->c = id;
        for (int k = 0; k < count; k++)
            into[k] = value[k] >= 0 &&
                              (kind != CBT_INTO ||
                               cb_may_reach(
                                   NodeType(cb_uncast(CallArgAt(n, k))), type))
                          ? value[k]
                          : CBX_OTHER;
        cb_tie(f, id, kind, into, count, n);
    }
    for (int i = 0; i < total; i++)
        f->made[i] = made[i];
    f->nmade = total;
}

// The call `n` takes argument `i`: makes a place for each pointer that is
// @owned in the struct it leads to.
[[cccc::comptime]] void cb_know_owned(struct CbFn *f, Node *n, int i) {
    Node *to = cb_led_to(CallArgAt(n, i)), *field[CB_MAX_FIELDS];
    if (!to || !cb_type_owns(NodeType(to)) || !cb_place_root(f, to) ||
        !(cb_proven(f, n) || cb_param_has(cb_function_type(n), i, "owned")))
        return;
    bool copying = f->copying;
    f->copying   = true;
    int count    = cb_fields(f, NodeType(to), to, field, 0);
    for (int k = 0; k < count; k++) {
        int slot = cb_marked(field[k], "owned") ? cb_place(f, field[k]) : -1;
        if (slot >= 0)
            cb_step(f, CBO_KNOW, slot, 0, n)->c = f->slot[slot].known;
    }
    f->copying = copying;
}

[[cccc::comptime]] int cb_call(struct CbFn *f, Node *n) {
    Obj  *fn   = NodeKind(n) == NK_FUNCALL ? cb_callee(n) : 0;
    Type *type = cb_function_type(n);
    bool keep = f->keep, proven = cb_proven(f, n);
    int  holder = f->holder, lent = f->nlent;
    f->keep   = false;
    f->holder = CBH_OUT;
    if (!fn)
        cb_value(f, CallCallee(n));
    else if (cb_returns_twice(fn))
        f->opaque = n;
    const struct CbLibc *row   = cb_libc(fn);
    int                  count = CallArgCount(n);
    int                 *value = __builtin_alloca((count + 1) * sizeof(int));
    char                *how   = __builtin_alloca(count + 1);
    bool                *changes = __builtin_alloca(count + 1);
    bool                 ended = false, filled = false, changing = false;
    for (int i = 0; i < count; i++) {
        how[i] = 'k';
        if (row) {
            if (row->args[0] && !ended)
                ended = !row->args[i];
            how[i] = ended || !row->args[0] ? '-' : row->args[i];
        }
        if (cb_param_has(type, i, "owned")) {
            how[i] = 'h';
            if (cb_param_has(type, i, "noescape"))
                cb_report(n, "a parameter is %s", "@owned or @noescape, not both");
        }
        else if (cb_param_makes(type, i))
            how[i] = 'o';
        else if (!row && (cb_param_has(type, i, "noescape") ||
                          (fn && ObjRegion(fn, "borrowed"))))
            how[i] = '-';
        Node *arg  = CallArgAt(n, i);
        changes[i] = !row && how[i] != 'o' &&
                     cb_may_change(type && i < TypeParamCount(type)
                                       ? TypeParamAt(type, i)
                                       : 0,
                                   arg);
        changing   = changing || changes[i];
        filled     = filled || (row && how[i] == '-' && cb_fills(type, i, arg));
    }
    for (int i = 0; i < count; i++) {
        Node *arg = CallArgAt(n, i);
        // Where the call may keep a local's address, or return it.
        f->keep = row ? (proven && how[i] == 'k') ||
                            (keep && (row->result == 'j' ? i == 1
                                      : strchr("asi", row->result) && !i))
                      : proven;
        // An address that the result may hold goes where that goes.
        bool back = row ? strchr("asi", row->result) ? !i
                          : row->result == 'j' && i == 1
                        : cb_is_pointer(NodeType(n)) || cb_is_struct(NodeType(n));
        f->holder = how[i] != '-' || (back && holder == CBH_OUT) ? CBH_OUT
                                                                 : CBH_LENT;
        if (changes[i] && !cb_is_pointer(NodeType(arg)) &&
            !cb_is_array(NodeType(arg)) && cb_place_root(f, arg)) {
            // A struct by value: what it owns is passed, not the struct.
            how[i] = 'v';
            cb_lvalue(f, cb_uncast(arg));
            value[i] = cb_part(f, arg, false);
            if (value[i] < 0)
                value[i] = cb_base(f, arg);
            int local = cb_local(f, cb_place_root(f, arg));
            if (local >= 0) {
                CB_GROW(f, lent, nlent, lent_cap);
                f->lent[f->nlent++] = local;
            }
        } else if (how[i] == 'o' || how[i] == 'g') {
            Node *made = cb_uncast(arg);
            value[i]   = -1;
            if (NodeKind(made) == NK_ADDR) {
                Node *to   = cb_uncast(NodeLhs(made));
                Obj  *root = row ? 0 : cb_place_root(f, to);
                int   out  = root ? cb_local(f, root) : -1;
                if (out >= 0)
                    f->local[out].out = true;
                value[i] = NodeKind(to) == NK_VAR
                               ? cb_variable(f, NodeVarObj(to))
                               : cb_lvalue(f, to);
            } else
                cb_value(f, arg);
        } else {
            value[i] = cb_value(f, arg);
            // Different members are different whatever their type.
            Node *whole = cb_uncast(arg);
            if (NodeKind(whole) == NK_ADDR)
                whole = cb_uncast(NodeLhs(whole));
            else if (!cb_is_array(NodeType(whole)))
                continue;
            int part = changing && value[i] >= 0
                           ? cb_enter_part(f, whole, true)
                           : -1;
            if (part >= 0)
                value[i] = cb_settled(f, part, n);
        }
    }
    f->keep   = keep;
    f->holder = holder;
    for (int i = 0; i < count; i++)
        if (value[i] >= 0 && (how[i] == '-' || how[i] == 'k'))
            cb_step(f, CBO_PASS, value[i],
                    how[i] == '-' ? CBP_BORROW : CBP_UNKNOWN, n);
    bool moves = row && row->result == 'r';
    for (int i = 0; i < count; i++)
        if (value[i] >= 0 && (how[i] == 'h' || (how[i] == 'f' && !moves))) {
            cb_know_owned(f, n, i);
            Type *to = how[i] == 'h' ? TypeBase(TypeParamAt(type, i)) : 0;
            cb_step(f, CBO_RELEASE, value[i],
                    !to                         ? CBR_FREE
                    : TypeKind(to) == TK_VOID ? CBR_BLUR
                                              : CBR_HAND,
                    n)
                ->c = cb_object(f);
        }
    for (int i = 0; i < count; i++)
        for (int j = i + 1; j < count; j++)
            if (value[i] >= 0 && value[j] >= 0 && (changes[i] || changes[j]))
                cb_step(f, CBO_OVERLAP, value[i], value[j], n)->c =
                    CBC_ARGS(i, j) | (changes[i] ? CBC_FIRST : 0) |
                    (changes[j] ? CBC_SECOND : 0);
    for (int i = 0; i < count; i++)
        if (value[i] >= 0 && changes[i])
            cb_step(f, CBO_CHANGE, value[i], i, n);
    Type *result   = NodeType(n);
    Type *returned = type ? TypeReturnType(type) : 0;
    bool  nullable = returned && ParamHasAttr(returned, "nullable");
    bool  owned    = returned && ParamHasAttr(returned, "owned");
    int   ties     = CBT_NONE;
    bool  makes    = !row && cb_is_struct(result) && cb_shares(f, result);
    if (makes || (cb_is_pointer(result) && !owned && !CallIsNoreturn(n) &&
                  TypeKind(TypeBase(result)) != TK_FUNC)) {
        if (row)
            ties = row->result == 'i' || row->result == 'j' ? CBT_INSIDE
                                                            : CBT_NONE;
        else if (returned && cb_from_count(returned, fn) >= 0) {
            ties = CBT_SAID;
            cb_check_names(type, fn, n);
        } else
            ties = CBT_INTO;
    }
    int *from = __builtin_alloca((count + 1) * sizeof(int));
    for (int i = 0; i < count; i++) {
        from[i] = CBX_OTHER;
        if (value[i] < 0 || ties == CBT_NONE ||
            !strchr("-kv", how[i]) ||
            (ties == CBT_INSIDE && i != (row->result == 'j')) ||
            (ties == CBT_INTO && !makes &&
             !cb_may_reach(NodeType(cb_uncast(CallArgAt(n, i))), result)) ||
            (ties == CBT_SAID && !cb_says_from(returned, fn, i)))
            continue;
        from[i] = value[i];
        if (f->slot[value[i]].place) {
            // The call makes the place unknown.
            from[i] = cb_temp(f);
            cb_step(f, CBO_COPY, from[i], value[i], n);
            f->slot[from[i]].copy = value[i] + 1;
        }
    }
    if (!row)
        cb_step(f, CBO_GLOBALS, 0, 0, n);
    int  copied[CB_MAX_FIELDS], ncopied = 0;
    bool copies = row && cb_copies(f, fn, n);
    if (copies)
        ncopied = cb_read_fields(f, cb_led_to(CallArgAt(n, 1)), copied, n);
    if (!copies && (!row || row->result == 'a' || filled)) {
        cb_step(f, CBO_LOSEALL, 0, 0, n)->c = row != 0;
        for (int i = lent; i < f->nlent; i++)
            cb_step(f, CBO_LENT, f->lent[i], 0, n);
    }
    f->nlent = lent;
    if (copies)
        cb_write_fields(f, cb_led_to(CallArgAt(n, 0)), copied, ncopied,
                        value[0], n);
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
                cb_step(f, CBO_STORE, value[i],
                        f->slot[value[i]].owned ? CBM_OWNED : CBM_BLUR, n)
                    ->c = value[i] + 1;
        }
    if (CallIsNoreturn(n)) {
        cb_cut(f);
        return CBX_OTHER;
    }
    if (makes)
        cb_make_fields(f, n, ties, from, count);
    if (!cb_is_pointer(result))
        return CBX_OTHER;
    if (row && strchr("as", row->result))
        return count ? value[0] : CBX_OTHER;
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
    if (!nullable && TypeKind(TypeBase(result)) == TK_FUNC)
        return CBX_OTHER;
    int slot = cb_temp(f), id = cb_object(f);
    cb_step(f, CBO_EXTERN, slot, nullable ? CBE_MAYBE : CBE_UNTOLD, n)->c = id;
    if (ties != CBT_NONE)
        cb_tie(f, id, ties, from, count, n);
    if (fn && !strcmp(ObjName(fn), "__builtin_alloca"))
        f->origin[id] = f->origin[id + 1] = CBT_STACK;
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

// The pointer that `p + i` counts from.
[[cccc::comptime]] int cb_sum(struct CbFn *f, Node *n) {
    int a = cb_value(f, NodeLhs(n)), b = cb_value(f, NodeRhs(n));
    if (!cb_is_pointer(NodeType(n)))
        return CBX_OTHER;
    a = a >= 0 ? a : b >= 0 ? b : CBX_OTHER;
    if (a >= 0 && cb_type_owns(TypeBase(NodeType(n))))
        cb_step(f, CBO_ARRAY, a, 0, n);
    return a;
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
            Node *whole = cb_is_pointer(NodeType(n)) ? cb_read_from(n) : 0;
            if (whole && cb_shares(f, NodeType(whole)))
                return cb_member_of(f, n, whole);
            f->through = CBX_OTHER;
            int slot = cb_lvalue(f, n), through = f->through;
            if (cb_is_struct(NodeType(n)) && cb_shares(f, NodeType(n)))
                cb_spend(f, n);
            if (!cb_is_pointer(NodeType(n)))
                return CBX_OTHER;
            if (slot < 0 && through >= 0 && !cb_place_root(f, n)) {
                // Read through what a call returned.
                int id = cb_object(f);
                slot   = cb_temp(f);
                cb_step(f, CBO_EXTERN, slot, CBE_UNTOLD, n)->c = id;
                cb_tie(f, id, CBT_INTO, &through, 1, n);
                return slot;
            }
            if (slot >= 0 && f->slot[slot].place)
                cb_step(f, CBO_KNOW, slot, 0, n)->c = f->slot[slot].known;
            return slot >= 0 ? cb_settled(f, slot, n) : slot;
        }
        case NK_ADDR:
            if (!NodeIsRmwAddress(n))
                cb_take_address(f, NodeLhs(n));
            return cb_address(f, NodeLhs(n));
        case NK_CAST: {
            Type *to = NodeType(n), *from = NodeType(NodeLhs(n));
            if (TypeKind(to) == TK_BOOL && cb_is_pointer(from))
                return cb_test(f, NodeLhs(n));
            int holder = f->holder;
            if (!cb_is_pointer(to) && TypeKind(to) != TK_VOID)
                f->holder = CBH_OUT;
            int value = cb_value(f, NodeLhs(n));
            f->holder = holder;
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
            int from = cb_sum(f, n);
            // `p = p + 1` leaves p in the same array.
            if (from < 0 || (f->moving && cb_place_root(f, n) == f->moving))
                return from;
            int part = cb_enter_part(f, n, false);
            return part >= 0 ? cb_settled(f, part, n) : from;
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
            int local = var && cb_is_struct(ObjType(var)) ? cb_local(f, var) : -1;
            if (local >= 0)
                cb_step(f, CBO_ZERO, local, 0, n);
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
            int holder = f->holder;
            f->holder  = CBH_OUT;
            for (int i = 0; i < count; i++) {
                int value = cb_value(f, kid[i]);
                if (value >= 0 && cb_is_pointer(NodeType(kid[i])))
                    cb_step(f, CBO_PASS, value, CBP_UNKNOWN, n);
            }
            f->holder = holder;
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
    int  depth = f->depth, loose = f->nloose;
    int  slot = CBX_OTHER, other = CBX_OTHER;
    bool cut  = false; // only some of the bits are tested
    for (;;) {
        int kind = NodeKind(n);
        if (kind == NK_CAST && (TypeKind(NodeType(n)) == TK_BOOL ||
                                !cb_is_pointer(NodeType(NodeLhs(n))))) {
            cut = cut || (TypeKind(NodeType(n)) != TK_BOOL &&
                          TypeSize(NodeType(n)) < TypeSize(NodeType(NodeLhs(n))));
            n = NodeLhs(n);
        } else if (kind == NK_NOT) {
            int swap = yes;
            yes      = no;
            no       = swap;
            n        = NodeLhs(n);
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
        else if (a >= 0 && b >= 0) {
            slot  = a;
            other = b;
        }
        if (kind == NK_EQ) {
            int swap = yes;
            yes      = no;
            no       = swap;
        }
    } else
        slot = cb_value(f, n);
    int test = slot < 0 && !cut ? cb_note_test(f, n) : 0;
    if (slot < 0 && f->depth == depth && f->nloose == loose) {
        cb_edge(f, f->at, yes);
        f->edge[f->nedge - 1].test = test;
        cb_edge(f, f->at, no);
        f->edge[f->nedge - 1].test = -test;
        return;
    }
    int set = cb_block(f), null = cb_block(f);
    cb_edge(f, f->at, set);
    f->edge[f->nedge - 1].test = test;
    cb_edge(f, f->at, null);
    f->edge[f->nedge - 1].test = -test;
    cb_enter(f, set);
    if (other >= 0)
        cb_step(f, CBO_APART, slot, other, n);
    else if (slot >= 0)
        cb_step(f, CBO_NOTNULL, slot, 0, n);
    cb_settle(f, depth, loose, n);
    cb_edge(f, set, yes);
    cb_enter(f, null);
    if (slot >= 0 && other < 0)
        cb_step(f, CBO_ISNULL, slot, 0, n);
    cb_settle(f, depth, loose, n);
    cb_edge(f, null, no);
    f->depth  = depth;
    f->nloose = loose;
}

// ---- Statements ------------------------------------------------------------

[[cccc::comptime]] void cb_full(struct CbFn *f, Node *n) {
    int  depth = f->depth, loose = f->nloose;
    bool keep   = f->keep;
    int  holder = f->holder;
    f->keep     = false;
    f->holder   = CBH_USED;
    cb_value(f, n);
    f->keep   = keep;
    f->holder = holder;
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
        cb_begin(f, var, n);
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
    if (f->nshadow)
        cb_step(f, CBO_KEPT, 0, 0, at);
    // What `main` holds at the end lasts as long as the program.
    if (!f->main)
        cb_leave(f, f->inside, -1, at);
    cb_step(f, CBO_EXIT, 0, 0, at);
}

[[cccc::comptime]] void cb_stmt(struct CbFn *f, Node *n) {
    f->proves = f->proves || NodeRegion(n, "borrowed");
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
            Node *what = NodeLhs(n);
            int   in[CB_MAX_FIELDS], count = 0;
            f->keep = what && cb_is_pointer(NodeType(what));
            if (what && cb_is_struct(NodeType(what)))
                count = cb_struct_value(f, what, in);
            else
                in[0] = cb_value(f, what);
            for (int i = 0; i < count; i++)
                if (in[i] >= 0)
                    cb_step(f, CBO_GIVEN, in[i], 0, n);
            if (f->keep && in[0] >= 0)
                cb_step(f, CBO_RETURN, in[0], f->owner, n);
            f->keep = false;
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
    f->proves = f->strict;
    f->inside = -1;
    f->main   = !strcmp(ObjName(fn), "main");
    f->owner  = ParamHasAttr(TypeReturnType(ObjType(fn)), "owned");
    cb_enter(f, cb_block(f));
    cb_open_scope(f);
    Type *type = ObjType(fn);
    cb_check_names(type, fn, FnBody(fn));
    f->given   = malloc((FnParamCount(fn) + 1) * sizeof *f->given);
    for (int i = 0; i < FnParamCount(fn); i++) {
        Obj *param  = FnParamAt(fn, i);
        int  slot   = cb_variable(f, param);
        f->given[i] = -1;
        f->promises = f->promises || cb_param_has(type, i, "noescape");
        cb_begin(f, param, 0);
        if (slot < 0)
            continue;
        f->slot[slot].declared = true;
        cb_declare(f, slot);
        bool           nullable = cb_param_has(type, i, "nullable");
        struct CbStep *s;
        if (cb_param_has(type, i, "owned") && cb_param_has(type, i, "noescape"))
            cb_report(FnBody(fn), "a parameter is %s",
                      "@owned or @noescape, not both");
        if (cb_param_has(type, i, "owned"))
            s = cb_step(f, CBO_ALLOC, slot, nullable ? CBA_MAYBE : CBA_MADE, 0);
        else
            s = cb_step(f, CBO_EXTERN, slot, nullable ? CBE_MAYBE : CBE_GIVEN,
                        0);
        s->c        = cb_object(f);
        f->given[i] = s->c;
        if (TypeIsConst(TypeBase(ObjType(param)))) {
            f->slot[slot].fixed = true;
            f->origin[s->c]     = slot;
        }
    }
    cb_stmt(f, FnBody(fn));
    cb_leave_function(f, 0);
    for (int i = 0; i < f->nlocal; i++)
        for (int at = f->local[i].places; at >= 0; at = f->slot[at].beside)
            f->slot[at].own = f->slot[at].plain && !f->local[i].out;
    for (int i = 0; f->taken.count && i < f->nplace; i++) {
        struct CbSlot *s = &f->slot[f->place[i]];
        s->taken         = s->last && cb_map_get(&f->taken, s->last);
    }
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
