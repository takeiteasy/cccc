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

// How far each unbounded string has been read, so that a loop over one does not
// start again at every access. Part of <cccc/checked.h>.

#ifndef __CCCC_CHECKED_SCANS_H
#define __CCCC_CHECKED_SCANS_H

#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <cccc/reflection.h>

// ---- Which strings ---------------------------------------------------------

[[cccc::comptime]] struct CcSeen *cc_seen_of(struct CcFn *f, Node *root) {
    int i = f->nseen ? cc_map_get(&f->seen_at, root) : 0;
    return i ? &f->seen[i - 1] : 0;
}

[[cccc::comptime]] Node *cc_scan_of(struct CcFn *f, struct CcSeen *seen) {
    return seen ? Quote("&$1[$2]", CopyNode(f->scans),
                        MakeIntLiteral(seen->index))
                : Quote("(struct __cccc_scan *)0");
}

[[cccc::comptime]] void cc_note_elem(struct CcFn *f, Type *pointer) {
    Type *elem = TypeBase(pointer);
    f->elems |= TypeKind(elem) == TK_VOID ? ~0 : TypeSize(elem);
}

// Files the expression `slot` under its scan. It is found again by its node, as
// the checks rewrite what leads to it.
[[cccc::comptime]] void cc_add_seen(struct CcFn *f, Node *slot) {
    const void *key = cc_key(slot);
    int         i   = 0;
    for (int at = cc_map_slot(&f->scanned, key);
         !i && (at = cc_map_find(&f->scanned, key, at)) >= 0;
         at = (at + 1) & f->scanned.mask)
        if (cc_same(f->seen[f->scanned.value[at] - 1].slot, slot))
            i = f->scanned.value[at];
    if (!i) {
        bool shared         = !cc_private(f, slot);
        f->seen[f->nseen++] = (struct CcSeen){CopyNode(slot), 0, shared};
        f->nseen_shared += shared;
        i = f->nseen;
        cc_map_add(&f->scanned, key, i);
    }
    cc_map_add(&f->seen_at, slot, i);
}

// Counts the pointers to unbounded strings, and the locals that may be given
// one, or adds them once there is room.
[[cccc::comptime]] int cc_find_seen(struct CcFn *f, Node *n) {
    int kind = NodeKind(n), found = 0;
    if ((kind == NK_VAR || kind == NK_MEMBER || kind == NK_DEREF) &&
        TypeKind(NodeType(n)) == TK_PTR) {
        struct CcDecl d      = cc_decl_of(f->fn, n);
        bool          follow = false;
        if (cc_open_string(d)) {
            cc_note_elem(f, d.type);
            follow = cc_private(f, n) || cc_shared(f, n);
        }
        struct CcCarry *carry = cc_carry_of(f, n);
        if (carry && carry->selem) {
            cc_note_elem(f, ObjType(carry->var));
            follow = true;
        }
        if (follow && f->seen)
            cc_add_seen(f, n);
        found += follow;
    }
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        found += cc_find_seen(f, kid[i]);
    return found;
}

// Places the scans, with none read yet.
[[cccc::comptime]] void cc_start_seen(struct CcFn *f) {
    if (!f->nseen)
        return;
    int own = 0, shared = f->nseen - f->nseen_shared;
    for (int i = 0; i < f->nseen; i++)
        f->seen[i].index = f->seen[i].shared ? shared++ : own++;
    f->scans = MakeLocalVarUnique(
        MakeArray(GetType("struct __cccc_scan"), f->nseen));
    cc_prepend(f, Quote("__cccc_scans_forget($1, $2);", CopyNode(f->scans),
                        MakeIntLiteral(f->nseen)));
}

// ---- What ends a scan ------------------------------------------------------

[[cccc::comptime]] Node *cc_forget_scans(struct CcFn *f, bool shared_only) {
    int count = shared_only ? f->nseen_shared : f->nseen;
    return count ? Quote("__cccc_scans_forget($1 + $2, $3)",
                         CopyNode(f->scans), MakeIntLiteral(f->nseen - count),
                         MakeIntLiteral(count))
                 : 0;
}

// Runs `step` between working out `value` and using it.
[[cccc::comptime]] void cc_step_after(Node *value, Node *step) {
    if (TypeKind(NodeType(value)) == TK_VOID) {
        ReplaceNode(value, MakeComma(cc_move(value), step));
        return;
    }
    Type *type = NodeType(value);
    Node *held = MakeLocalVarUnique(TypeUnqualified(type));
    Node *next = MakeAssign(held, cc_move(value));
    ReplaceNode(value,
                MakeCast(MakeComma(MakeComma(next, step), CopyNode(held)),
                         type));
}

// A pointer given a new value is scanned afresh, as is any that may be the same
// one spelled otherwise.
[[cccc::comptime]] void cc_forget_seen(struct CcFn *f, Node *assign) {
    if (!f->nseen)
        return;
    struct CcSeen *seen = cc_seen_of(f, NodeLhs(assign));
    Node          *step = 0;
    if (seen && !seen->shared)
        step = Quote("($1[$2].from = 0)", CopyNode(f->scans),
                     MakeIntLiteral(seen->index));
    else if (seen || cc_open_string(cc_decl_of(f->fn, NodeLhs(assign))))
        step = cc_forget_scans(f, true);
    if (step)
        cc_step_after(NodeRhs(assign), step);
}

#define CCS_NOTHING 0
#define CCS_CUT     1 // a null it stores ends the scans it lands in
#define CCS_FORGET  2 // the same, but the lvalue is not to be read again

// What a store does to the scans. Asked before anything is rewritten.
[[cccc::comptime]] int cc_ends_scans(struct CcFn *f, Node *assign) {
    if (!f->nseen || f->making || cc_note_alias(f, assign))
        return CCS_NOTHING;
    Node *lvalue = cc_unalias(f, NodeLhs(assign));
    Type *type   = NodeType(lvalue);
    int   kind   = NodeKind(lvalue);
    if (cc_scalar(type)) {
        bool bits = kind == NK_MEMBER && MemberIsBitfield(NodeMember(lvalue));
        if ((!bits && !(f->elems & TypeSize(type))) || cc_private(f, lvalue))
            return CCS_NOTHING;
    }
    int base = NodeKind(cc_slot_base(lvalue));
    if (TypeIsVolatile(type) || TypeIsAtomic(type) ||
        (base != NK_VAR && base != NK_DEREF))
        return CCS_FORGET;
    return CCS_CUT;
}

[[cccc::comptime]] Node *cc_cut_scans(struct CcFn *f, Node *address,
                                      Node *value, long size) {
    Node *cut = Quote("__cccc_scans_cut($1, $2, (const void *)($3), $4)",
                      CopyNode(f->scans), MakeIntLiteral(f->nseen), address,
                      MakeIntLiteral(size));
    return value ? Quote("($1 == 0 ? $2 : (void)0)", value, cut) : cut;
}

// Follows the store `n`, now rewritten around `lvalue`, with its cut.
[[cccc::comptime]] void cc_cut_after(struct CcFn *f, Node *n, Node *lvalue) {
    Node *base = cc_slot_base(lvalue), *stored;
    if (NodeKind(base) == NK_DEREF) { // its address is worked out once
        Node *address = NodeLhs(base);
        Node *at      = MakeLocalVarUnique(cc_value_type(address));
        NodeSetLhs(base, CopyNode(at));
        stored = CopyNode(lvalue);
        NodeSetLhs(base, MakeAssign(at, address));
    } else {
        stored = CopyNode(lvalue);
    }
    Node *whole = stored; // a bit-field has no address, but its struct does
    if (NodeKind(stored) == NK_MEMBER && MemberIsBitfield(NodeMember(stored)))
        whole = NodeLhs(stored);
    Type *type = NodeType(whole);
    Node *cut  = cc_cut_scans(f, Quote("&$1", CopyNode(whole)),
                              cc_scalar(type) ? CopyNode(stored) : 0,
                              TypeSize(type));
    ReplaceNode(n, MakeComma(MakeComma(cc_move(n), cut), stored));
}

// The same where the lvalue is not read again: any null it stores will do.
[[cccc::comptime]] void cc_forget_after(struct CcFn *f, Node *n) {
    Type *type   = NodeType(n);
    Node *forget = cc_forget_scans(f, false);
    if (!cc_scalar(type)) {
        cc_step_after(n, forget);
        return;
    }
    Node *held = MakeLocalVarUnique(TypeUnqualified(type));
    Node *next = MakeAssign(held, cc_move(n));
    next = MakeComma(next, Quote("($1 == 0 ? $2 : (void)0)", CopyNode(held),
                                 forget));
    ReplaceNode(n, MakeCast(MakeComma(next, CopyNode(held)), type));
}

// What a function of the C library does to the scans, where it has no libc row.
#define CCL_KEEPS   0
#define CCL_SHARED  1 // may hand out memory again: not that of a local's string
#define CCL_PRINTS  2 // writes as much as it returns to its first argument
#define CCL_ANY     3 // writes memory that its arguments do not name
#define CCL_UNKNOWN 4

[[cccc::comptime]] int cc_libc_effect(Obj *callee) {
    static const struct {
        const char *name;
        int         effect;
    } effects[] = {
        {"malloc", CCL_SHARED},   {"calloc", CCL_SHARED},
        {"realloc", CCL_SHARED},  {"aligned_alloc", CCL_SHARED},
        {"free", CCL_SHARED},     {"sprintf", CCL_PRINTS},
        {"vsprintf", CCL_PRINTS}, {"strtok", CCL_ANY},
        {"strerror", CCL_ANY},    {"memcpy", CCL_ANY},
        {"memmove", CCL_ANY},     {"memset", CCL_ANY},
        {"snprintf", CCL_ANY},    {"vsnprintf", CCL_ANY},
        {"read", CCL_ANY},        {"fread", CCL_ANY},
        {"fgets", CCL_ANY},       {"strcpy", CCL_ANY},
        {"strncpy", CCL_ANY},     {"strcat", CCL_ANY},
        {"strncat", CCL_ANY}};
    if (!callee || ObjIsStatic(callee) || FnBody(callee))
        return CCL_UNKNOWN;
    const char *name = ObjName(callee);
    if (!strncmp(name, "__builtin_", 10))
        name += 10;
    for (int i = 0; i < (int)(sizeof effects / sizeof *effects); i++)
        if (*name == *effects[i].name && !strcmp(name, effects[i].name))
            return effects[i].effect;
    return cc_leaves_pointers(name) ? CCL_KEEPS : CCL_UNKNOWN;
}

// Forgets the local string `arg` leads to, if `type` lets a callee write to it.
[[cccc::comptime]] Node *cc_forget_passed(struct CcFn *f, Node *arg,
                                          Type *type) {
    struct CcSeen *seen = cc_seen_of(f, cc_root(arg));
    if (!seen || seen->shared || TypeKind(type) != TK_PTR ||
        TypeIsConst(TypeBase(type)))
        return 0;
    return Quote("($1[$2].from = 0)", CopyNode(f->scans),
                 MakeIntLiteral(seen->index));
}

// What `call` does to the scans besides writing where the libc row `row` says,
// or what it prints. To run once its arguments are worked out.
[[cccc::comptime]] Node *cc_forget_reached(struct CcFn *f, Node *call,
                                           Type *type, Obj *row) {
    if (!f->nseen || cc_helper_call(call))
        return 0;
    if (row && strcmp(ObjName(row), "__cccc_libc_qsort"))
        return 0;
    int effect = row ? CCL_UNKNOWN : cc_libc_effect(cc_named_callee(call));
    if (effect == CCL_KEEPS || effect == CCL_PRINTS)
        return 0;
    Node *forget = cc_forget_scans(f, effect != CCL_ANY);
    if (effect != CCL_UNKNOWN)
        return forget;
    for (int i = 0; i < CallArgCount(call); i++) {
        Node *arg    = CallArgAt(call, i);
        Node *passed = cc_forget_passed(f, arg,
                                        i < TypeParamCount(type)
                                            ? TypeParamAt(type, i)
                                            : NodeType(arg));
        if (passed)
            forget = cc_then(forget, passed);
    }
    return forget;
}

// What a block call, or an operation that stores through a pointer, does to the
// scans. Asked before anything is rewritten.
[[cccc::comptime]] Node *cc_forget_through(struct CcFn *f, Node *n) {
    int kind = NodeKind(n);
    if (!f->nseen ||
        (kind != NK_BLOCK_CALL && kind != NK_CAS && kind != NK_EXCH &&
         kind != NK_ASTORE && kind != NK_OVERFLOW_ARITH))
        return 0;
    Node *forget = kind == NK_BLOCK_CALL ? cc_forget_scans(f, true) : 0;
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++) {
        Type *type = NodeType(kid[i]);
        if (kind == NK_BLOCK_CALL) {
            Node *passed = cc_forget_passed(f, kid[i], type);
            if (passed)
                forget = cc_then(forget, passed);
        } else if (TypeKind(type) == TK_PTR &&
                   (TypeKind(TypeBase(type)) == TK_VOID ||
                    !cc_scalar(TypeBase(type)) ||
                    (f->elems & TypeSize(TypeBase(type))))) {
            return cc_forget_scans(f, false);
        }
    }
    return forget;
}

// Whether parameter `i` of the libc row `row` is a buffer it fills.
[[cccc::comptime]] bool cc_fills(Obj *row, int i) {
    struct CcDecl d = {row ? TypeParamAt(ObjType(row), i) : 0, 0};
    return row && TypeKind(d.type) == TK_PTR && cc_ranged(d) &&
           !TypeIsConst(TypeBase(d.type));
}

// The writes a call to the libc function of `row` makes, given its arguments.
[[cccc::comptime]] Node *cc_write_scans(struct CcFn *f, Obj *row,
                                        struct CcScope *scope) {
    Node *writes = 0;
    int   n      = row ? TypeParamCount(ObjType(row)) : 0;
    for (int i = 0; i < n; i++) {
        if (!cc_fills(row, i))
            continue;
        struct CcDecl d = {TypeParamAt(ObjType(row), i), 0};
        Node         *lo = 0, *hi = 0;
        cc_range(d, scope->args[i], scope, false, &lo, &hi);
        writes = cc_then(writes,
                         Quote("__cccc_scans_write($1, $2, (const void *)($3), "
                               "(const void *)($4))",
                               CopyNode(f->scans), MakeIntLiteral(f->nseen), lo,
                               hi));
    }
    return writes;
}

// `call`, which returns how much it printed at `into`, and the write that was.
[[cccc::comptime]] Node *cc_print_scans(struct CcFn *f, Node *call,
                                        Node *into) {
    Node *length = MakeLocalVarUnique(GetType("int"));
    Node *write  = Quote("__cccc_scans_write($1, $2, (const void *)($3), "
                          "(const char *)($3) + ($4 < 0 ? 0 : $4) + 1)",
                          CopyNode(f->scans), MakeIntLiteral(f->nseen),
                          CopyNode(into), CopyNode(length));
    return MakeComma(MakeComma(MakeAssign(length, call), write),
                     CopyNode(length));
}

#endif // __CCCC_CHECKED_SCANS_H
