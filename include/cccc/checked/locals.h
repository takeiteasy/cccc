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

// Plain locals and chosen pointers. Part of <cccc/checked.h>.

#ifndef __CCCC_CHECKED_LOCALS_H
#define __CCCC_CHECKED_LOCALS_H

#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <cccc/reflection.h>

// ---- Plain locals ----------------------------------------------------------

// The local `n` gives a new value, if it is one that carries a range.
[[cccc::comptime]] struct CcCarry *cc_assigns(struct CcFn *f, Node *n) {
    if (NodeKind(n) != NK_ASSIGN || cc_steps(n))
        return 0;
    return cc_carry_of(f, NodeLhs(n));
}

// Drops the locals whose value changes by a route the pass does not see.
[[cccc::comptime]] void cc_scan_escapes(struct CcFn *f, Node *n, bool in_asm) {
    int     kind = NodeKind(n);
    Node   *var  = 0;
    if (kind == NK_ADDR && !NodeIsRmwAddress(n))
        var = NodeLhs(n);
    else if (kind == NK_VAR && in_asm)
        var = n;
    struct CcCarry *carry = var ? cc_carry_of(f, var) : 0;
    if (carry)
        carry->out = true;
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        cc_scan_escapes(f, kid[i], in_asm || kind == NK_ASM);
}

// The size of the terminator ending the rows `value` points at, as 1 if it
// depends on a carried one; 0 if they have none.
[[cccc::comptime]] long cc_row_slot(struct CcFn *f, Node *value,
                                    struct CcCarry **from) {
    Node         *root = cc_root(value);
    struct CcDecl d    = cc_decl_of(f->fn, root);
    *from              = 0;
    if (!cc_ranged(d)) {
        struct CcCarry *carry = cc_carry_of(f, root);
        if (!carry)
            carry = cc_row_carry(f, root);
        if (!carry || !(carry->from & CCR_NTROWS))
            return 0;
        *from = carry;
        return 1;
    }
    bool nt = cc_is_array(d.type)
                  ? (cc_flags(d) & CCF_NT) && cc_is_array(TypeBase(d.type))
                  : cc_is_array(TypeBase(d.type)) &&
                        (cc_has(d, "ntarray") ||
                         ParamHasAttr(TypeBase(d.type), "ntarray"));
    if (!nt)
        return 0;
    Type *elem = TypeBase(d.type);
    while (cc_is_array(elem))
        elem = TypeBase(elem);
    return TypeSize(elem);
}

// One round of following ranges from local to local.
[[cccc::comptime]] bool cc_scan_roots(struct CcFn *f, Node *n) {
    bool            changed = false, nt = false;
    struct CcCarry *carry   = cc_assigns(f, n);
    int             from    = carry ? cc_roots(f, NodeRhs(n), &nt) : 0;
    if (carry && cc_open_source(f, NodeRhs(n)))
        from |= CCR_STRING;
    if (from && cc_is_array(TypeBase(ObjType(carry->var)))) {
        struct CcCarry *source = 0;
        if (cc_row_slot(f, NodeRhs(n), &source))
            from |= CCR_NTROWS;
    }
    if (from) {
        changed     = (from & ~carry->from) || (nt && !carry->nt);
        carry->from |= from;
        carry->nt   = carry->nt || nt;
    }
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        if (cc_scan_roots(f, kid[i]))
            changed = true;
    return changed;
}

[[cccc::comptime]] void cc_may_carry(struct CcFn *f, Obj *var,
                                    struct CcDecl d) {
    Type *type = ObjType(var);
    if (TypeKind(type) != TK_PTR || cc_kind(d) || ObjIsStatic(var) ||
        TypeIsVolatile(type) || TypeIsAtomic(type) || ObjIsCaptured(var))
        return;
    f->carry[f->ncarry++] = (struct CcCarry){var};
    cc_map_add(&f->carried, var, f->ncarry);
}

// Which locals and plain parameters take a range, and from what.
[[cccc::comptime]] void cc_find_carries(struct CcFn *f) {
    f->ncarry = 0;
    cc_map_clear(&f->carried);
    for (int i = 0; i < f->nlocal; i++) {
        Obj *var = f->local[i];
        cc_may_carry(f, var, (struct CcDecl){ObjType(var), 0});
    }
    // A parameter's attributes are on the function type.
    for (int i = 0; i < FnParamCount(f->fn); i++)
        cc_may_carry(f, FnParamAt(f->fn, i),
                     (struct CcDecl){TypeParamAt(ObjType(f->fn), i), 0});
    for (int i = 0; i < f->njoined; i++) {
        f->carry[f->ncarry++] = (struct CcCarry){f->held[i]};
        cc_map_add(&f->carried, f->held[i], f->ncarry);
    }
    cc_scan_escapes(f, FnBody(f->fn), false);
    while (cc_scan_roots(f, FnBody(f->fn)))
        ;
}

// The locals that hold the carried ranges.
[[cccc::comptime]] void cc_hold_carries(struct CcFn *f) {
    Type *range = MakePointer(GetType("char"));
    for (int i = 0; i < f->ncarry; i++) {
        struct CcCarry *carry = &f->carry[i];
        if (carry->out)
            continue;
        if (carry->from & CCR_ACCESS) {
            carry->lo  = MakeLocalVarUnique(range);
            carry->hi  = MakeLocalVarUnique(range);
            carry->end = MakeLocalVarUnique(range);
        }
        if ((carry->from & CCR_ACCESS) && (carry->from & CCR_NTROWS))
            carry->slot = MakeLocalVarUnique(GetType("long"));
        if (carry->from & (CCR_EXTENT | CCR_MAYBE)) {
            carry->alo = MakeLocalVarUnique(range);
            carry->ahi = MakeLocalVarUnique(range);
        }
        if (carry->from & CCR_STRING) {
            carry->sbase = MakeLocalVarUnique(range);
            carry->selem = MakeLocalVarUnique(GetType("long"));
        }
        if (carry->from & CCR_SUB) {
            carry->wlo = MakeLocalVarUnique(range);
            carry->whi = MakeLocalVarUnique(range);
        }
    }
}

// ---- Conditions ------------------------------------------------------------

// A pointer chosen by `?:` or a statement expression is put in a local of its
// own, which then takes the range of whichever value was chosen.
[[cccc::comptime]] bool cc_chooses(Node *n) {
    int kind = NodeKind(n);
    if (kind != NK_COND && kind != NK_STMT_EXPR)
        return false;
    Type *type = NodeType(n);
    return type && TypeKind(type) == TK_PTR &&
           TypeKind(TypeBase(type)) != TK_FUNC;
}

[[cccc::comptime]] int cc_count_choices(Node *n) {
    int total = cc_chooses(n);
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        total += cc_count_choices(kid[i]);
    return total;
}

// Whether one of the values is `lvalue` moved along, as in `p = c ? p + 1 : 0`.
[[cccc::comptime]] bool cc_moves(Node *lvalue, Node *value) {
    Node *root = cc_root(value);
    if (NodeKind(root) == NK_COND)
        return cc_moves(lvalue, NodeThen(root)) ||
               cc_moves(lvalue, NodeElse(root));
    return cc_same(lvalue, root);
}

// The statement whose value a statement expression has, or NULL.
[[cccc::comptime]] Node *cc_value_of(Node *n) {
    int count = NodeChildCount(n);
    if (!count)
        return 0;
    Node *last = NodeChildAt(n, count - 1);
    return NodeKind(last) == NK_EXPR_STMT ? last : 0;
}

[[cccc::comptime]] bool cc_ranged_value(struct CcFn *f, Node *value) {
    bool nt = false;
    return cc_roots(f, value, &nt) != 0 || cc_open_source(f, value);
}

[[cccc::comptime]] bool cc_join_choice(struct CcFn *f, Node *n, Node *into) {
    if (cc_map_get(&f->chosen, n))
        return false;
    Node *first = 0, *second = 0, *last = 0;
    if (NodeKind(n) == NK_COND) {
        first  = NodeThen(n);
        second = NodeElse(n);
    } else {
        last  = cc_value_of(n);
        first = last ? NodeLhs(last) : 0;
    }
    if (!first || !(cc_ranged_value(f, first) ||
                    (second && cc_ranged_value(f, second))))
        return false;
    // A checked pointer moved along its own range is not compared.
    if (into && (cc_moves(into, first) || (second && cc_moves(into, second))))
        return false;
    // Not the value's own type, which has the attributes of one of the choices.
    Node *held = MakeLocalVarUnique(MakePointer(TypeBase(NodeType(n))));
    if (last) {
        NodeSetLhs(last, MakeAssign(CopyNode(held), first));
    } else {
        NodeSetThen(n, MakeAssign(CopyNode(held), first));
        NodeSetElse(n, MakeAssign(CopyNode(held), second));
    }
    Node *chosen             = cc_move(n);
    f->held[f->njoined]      = NodeVarObj(held);
    f->njoined++;
    cc_map_add(&f->chosen, chosen, 1);
    ReplaceNode(n, MakeComma(chosen, held));
    return true;
}

// `into` is the checked pointer that `n` is being assigned to, if any.
[[cccc::comptime]] bool cc_join(struct CcFn *f, Node *n, Node *into) {
    int  kind    = NodeKind(n);
    bool changed = false;
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++) {
        Node *child = kid[i];
        Node *next  = 0;
        if (kind == NK_ASSIGN && i == 1 && cc_stored(f, NodeLhs(n)).type)
            next = NodeLhs(n);
        else if (kind == NK_CAST || kind == NK_COND || kind == NK_COMMA)
            next = into;
        if (cc_join(f, child, next))
            changed = true;
    }
    if (cc_chooses(n) && cc_join_choice(f, n, into))
        changed = true;
    return changed;
}

// Puts `step` ahead of the function's body, and of the steps before it.
[[cccc::comptime]] void cc_prepend(struct CcFn *f, Node *step) {
    f->step[f->nstep++] = step;
}

// NodeSetNext walks what it is given, so each step is linked while nothing
// follows it, and the body is attached once.
[[cccc::comptime]] void cc_place_steps(struct CcFn *f) {
    if (!f->nstep)
        return;
    for (int i = f->nstep - 1; i > 0; i--)
        NodeSetNext(f->step[i], f->step[i - 1]);
    Node *body = FnBody(f->fn);
    NodeSetNext(f->step[0], NodeBody(body));
    NodeSetBody(body, f->step[f->nstep - 1]);
}

// Every range starts out as no range, ahead of the body.
[[cccc::comptime]] void cc_start_carries(struct CcFn *f) {
    for (int i = 0; i < f->ncarry; i++) {
        struct CcCarry *carry = &f->carry[i];
        if (carry->lo)
            cc_prepend(f, Quote("$1 = (char *)1, $2 = 0, $3 = 0;",
                                CopyNode(carry->lo), CopyNode(carry->hi),
                                CopyNode(carry->end)));
        if (carry->alo)
            cc_prepend(f, Quote("$1 = (char *)1, $2 = 0;",
                                CopyNode(carry->alo), CopyNode(carry->ahi)));
        if (carry->slot)
            cc_prepend(f, Quote("$1 = 0;", CopyNode(carry->slot)));
        if (carry->selem)
            cc_prepend(f, Quote("$1 = 0, $2 = 0;", CopyNode(carry->sbase),
                                CopyNode(carry->selem)));
        if (carry->wlo)
            cc_prepend(f, Quote("$1 = (char *)1, $2 = 0;",
                                CopyNode(carry->wlo), CopyNode(carry->whi)));
    }
}

// The start and element size of the string `value` points into, a size of 0 if
// it is in none. A null `*base` is the value itself.
[[cccc::comptime]] void cc_string_source(struct CcFn *f, Node *value,
                                         Node **base, Node **elem) {
    Node *inner = cc_chained(f, value);
    if (inner) {
        cc_string_source(f, NodeRhs(inner), base, elem);
        return;
    }
    Node           *root   = cc_root(value);
    struct CcDecl   d      = cc_decl_of(f->fn, root);
    struct CcCarry *source = cc_ranged(d) ? 0 : cc_carry_of(f, root);
    if (cc_open_string(d)) {
        // The whole string from the pointer, not from what was added to it.
        bool named = (NodeKind(root) == NK_VAR ||
                      NodeKind(root) == NK_MEMBER) &&
                     !cc_has_effects(root);
        *base = named ? Quote("(char *)($1)", CopyNode(root)) : 0;
        *elem = MakeIntLiteral(TypeSize(TypeBase(d.type)));
    } else if (source && source->selem) {
        *base = CopyNode(source->sbase);
        *elem = CopyNode(source->selem);
    } else {
        *base = Quote("(char *)0");
        *elem = MakeIntLiteral(0);
    }
}

// `q = v` also stores the ranges `v` comes with. All are worked out before any
// is stored, since `v` may be read through `q`.
[[cccc::comptime]] void cc_assign_carry(struct CcFn *f, Node *assign,
                                        struct CcCarry *carry) {
    Node          *value  = NodeRhs(assign);
    Node          *before = 0;
    struct CcRange  r;
    // Read before the source is, which rearranges `value`.
    struct CcCarry *rows = 0;
    long            slot = carry->slot ? cc_row_slot(f, value, &rows) : 0;
    Node           *base = 0, *elem = 0;
    // `q = r = s` takes what `r` holds, which is there once `r` is assigned.
    Node *chain = carry->selem ? cc_chained(f, value) : 0;
    if (carry->selem && !chain) {
        Node *inner = value;
        while (NodeKind(inner) == NK_CAST || NodeKind(inner) == NK_COMMA)
            inner = NodeKind(inner) == NK_CAST ? NodeLhs(inner)
                                               : NodeRhs(inner);
        if (NodeKind(inner) == NK_ASSIGN && !cc_steps(inner))
            chain = inner;
    }
    if (carry->selem && !chain)
        cc_string_source(f, value, &base, &elem);
    cc_source(f, value, &before, &r, carry->wlo != 0);
    // A source that is a whole object is its own.
    if (carry->wlo && !r.wlo && r.alo) {
        r.wlo = CopyNode(r.alo);
        r.whi = CopyNode(r.ahi);
    }
    Node *from[7] = {r.lo, r.hi, r.end, r.alo, r.ahi, r.wlo, r.whi};
    Node *into[7] = {carry->lo,  carry->hi,  carry->end, carry->alo,
                     carry->ahi, carry->wlo, carry->whi};
    Type *type    = MakePointer(GetType("char"));
    Node *stores  = 0;
    for (int i = 0; i < 7; i++) {
        if (!into[i])
            continue;
        Node *next = MakeLocalVarUnique(type);
        // No range is `lo` above `hi`.
        Node *got = from[i]
                        ? Quote("(char *)($1)", from[i])
                        : Quote(i == 0 || i == 3 || i == 5 ? "(char *)1"
                                                           : "(char *)0");
        before = cc_then(before, MakeAssign(next, got));
        stores = cc_then(stores, MakeAssign(CopyNode(into[i]), CopyNode(next)));
    }
    if (carry->slot) {
        Node *next = MakeLocalVarUnique(GetType("long"));
        before     = cc_then(before, MakeAssign(next, rows
                                                    ? CopyNode(rows->slot)
                                                    : MakeIntLiteral(slot)));
        stores     = cc_then(stores, MakeAssign(CopyNode(carry->slot),
                                                CopyNode(next)));
    }
    Node *held = MakeLocalVarUnique(TypeUnqualified(NodeType(value)));
    Node *late = 0; // read after the value
    if (carry->selem) {
        Node *start = MakeLocalVarUnique(type);
        Node *size  = MakeLocalVarUnique(GetType("long"));
        struct CcCarry *inner =
            chain ? cc_carry_of(f, NodeLhs(chain)) : 0;
        if (chain && inner && inner->selem) {
            base = CopyNode(inner->sbase);
            elem = CopyNode(inner->selem);
        } else if (chain) {
            struct CcDecl d = cc_decl_of(f->fn, NodeLhs(chain));
            elem = MakeIntLiteral(
                cc_open_string(d) ? TypeSize(TypeBase(d.type)) : 0);
        }
        Node *taken = 0;
        if (base)
            taken = MakeAssign(start, base);
        taken = cc_then(taken, MakeAssign(size, elem));
        if (chain)
            late = taken;
        else
            before = cc_then(before, taken);
        stores = cc_then(stores, MakeAssign(CopyNode(carry->sbase),
                                            base ? CopyNode(start)
                                                 : Quote("(char *)($1)",
                                                         CopyNode(held))));
        stores = cc_then(stores, MakeAssign(CopyNode(carry->selem),
                                            CopyNode(size)));
    }
    Node *next = cc_then(before, MakeAssign(held, cc_move(value)));
    if (chain)
        next = MakeComma(next, late);
    next       = MakeComma(next, MakeComma(stores, CopyNode(held)));
    NodeSetRhs(assign, MakeCast(next, NodeType(value)));
}

#endif // __CCCC_CHECKED_LOCALS_H
