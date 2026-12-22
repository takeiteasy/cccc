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

// Checked pointers: bounds attributes and the runtime checks they add.
// See docs/checked-pointers.md.

#ifndef __CCCC_CHECKED_H
#define __CCCC_CHECKED_H

#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <cccc/reflection.h>

// The runtime half, part of the checked program. Weak, so every input that
// includes this can define it.
#pragma cccc emit begin
extern int dprintf(int, const char *, ...);
extern void exit(int);

#pragma cccc emit end
// At a REPL prompt a failed check ends the line, not the session.
#ifdef __CCCC_REPL__
#pragma cccc emit begin
[[gnu::weak]]
void __cccc_bounds_stop(void) {
    __builtin_trap();
}
#pragma cccc emit end
#else
#pragma cccc emit begin
[[gnu::weak]]
void __cccc_bounds_stop(void) {
    exit(255);
}
#pragma cccc emit end
#endif
#pragma cccc emit begin
[[gnu::weak]]
void __cccc_bounds_fail(const char *what, const void *p,
                               unsigned long size, const void *lo,
                               const void *hi) {
    dprintf(2,
            "\n========== CHECKED BOUNDS VIOLATION ==========\n"
            "%s\n"
            "Address: %p\n"
            "Access size: %lu bytes\n"
            "Declared bounds: [%p, %p)\n"
            "==============================================\n",
            what, p, size, lo, hi);
    __cccc_bounds_stop();
}

[[gnu::weak]]
void *__cccc_check_bounds(const void *p, const void *lo,
                                 const void *hi, unsigned long size) {
    const char *at = (const char *)p, *first = (const char *)lo,
               *end = (const char *)hi;
    if (!at || at < first || at > end || (unsigned long)(end - at) < size)
        __cccc_bounds_fail("Checked-pointer access out of declared bounds", p,
                           size, lo, hi);
    return (void *)p;
}

// `base + count * elem`, refusing a count that leaves the address space.
[[gnu::weak]]
const void *__cccc_bounds_end(const void *base, long long count,
                                     unsigned long elem) {
    unsigned long bytes;
    if (count < 0 || __builtin_mul_overflow(count, elem, &bytes) ||
        (unsigned long)base + bytes < (unsigned long)base)
        __cccc_bounds_fail("Checked-pointer bounds are not a valid range", base,
                           elem, base, base);
    return (const char *)base + bytes;
}

// The range a plain local took from a checked pointer. `lo > hi` means it
// holds some other pointer, which is not checked.
[[gnu::weak]]
void *__cccc_check_copy(const void *p, const void *lo, const void *hi,
                        unsigned long size) {
    if ((const char *)lo > (const char *)hi)
        return (void *)p;
    return __cccc_check_bounds(p, lo, hi, size);
}

// Copying a pointer is not an access, so a range that is not one does not trap
// here: its end is NULL, and __cccc_copy_hi keeps it empty.
[[gnu::weak]]
const void *__cccc_copy_end(const void *base, long long count,
                            unsigned long elem) {
    unsigned long bytes;
    if (count < 0 || __builtin_mul_overflow(count, elem, &bytes) ||
        (unsigned long)base + bytes < (unsigned long)base)
        return 0;
    return (const char *)base + bytes;
}

// `past` bytes beyond `hi`, or `lo` itself when [lo, hi) is not a range.
[[gnu::weak]]
const void *__cccc_copy_hi(const void *lo, const void *hi,
                           unsigned long past) {
    if (!hi || (const char *)hi < (const char *)lo)
        return lo;
    return (const char *)hi + past;
}

[[gnu::weak]]
void __cccc_check_terminator(const void *p, unsigned long size,
                                    const void *terminator, int nonzero) {
    if (nonzero && (const char *)p + size > (const char *)terminator) {
        dprintf(2,
                "\n========== CHECKED TERMINATOR VIOLATION ==========\n"
                "Non-null store into a [[cccc::ntarray]] terminator slot\n"
                "Address: %p\n"
                "==================================================\n",
                p);
        __cccc_bounds_stop();
    }
}
#pragma cccc emit end

// Macros and tagged structs: every input that includes this shares one comptime
// program, where an enum would be declared twice.
#define CCK_NONE    0
#define CCK_SINGLE  1
#define CCK_ARRAY   2
#define CCK_NTARRAY 3

// Where a declaration's attributes are: on a type, or on a struct member.
struct CcDecl {
    Type   *type; // the declared pointer type
    Member *member;
};

// A plain local that takes its range from the checked pointers assigned to it,
// held in three locals of its own: accesses stop at `hi`, and a read may go on
// to `end`, past an ntarray's terminator.
struct CcCarry {
    Obj  *var;
    Node *lo, *hi, *end;
    bool  out;    // cannot be followed
    bool  rooted; // some assignment gives it a range
    bool  nt;     // that range may end at a terminator
};

struct CcFn {
    Obj            *fn;
    struct CcCarry *carry;
    int             ncarry;
    bool            checks;
};

// Where a bounds argument's parameter and member names lead.
struct CcScope {
    Obj   *fn;     // the function being rewritten
    Node  *object; // the struct holding the member
    Node **args;   // the call's arguments, for return bounds
};

[[cccc::comptime]] bool cc_has(struct CcDecl d, const char *name) {
    return d.member ? MemberHasAttr(d.member, name)
                    : ParamHasAttr(d.type, name);
}

[[cccc::comptime]] Node *cc_arg(struct CcDecl d, const char *name, int i) {
    return d.member ? MemberAttrArg(d.member, name, i)
                    : ParamAttrArg(d.type, name, i);
}

[[cccc::comptime]] int cc_kind(struct CcDecl d) {
    if (!d.type || TypeKind(d.type) != TK_PTR)
        return CCK_NONE;
    if (cc_has(d, "ntarray"))
        return CCK_NTARRAY;
    if (cc_has(d, "array"))
        return CCK_ARRAY;
    return cc_has(d, "single") ? CCK_SINGLE : CCK_NONE;
}

// ---- Declaration checks ----------------------------------------------------

[[cccc::comptime]] bool cc_has_effects(Node *n) {
    int kind = NodeKind(n);
    if (kind == NK_ASSIGN || kind == NK_FUNCALL || kind == NK_STMT_EXPR ||
        kind == NK_CAS || kind == NK_EXCH || kind == NK_ASTORE ||
        kind == NK_BLOCK_CALL || kind == NK_OVERFLOW_ARITH || kind == NK_ASM)
        return true;
    int count = NodeChildCount(n);
    for (int i = 0; i < count; i++)
        if (cc_has_effects(NodeChildAt(n, i)))
            return true;
    return false;
}

[[cccc::comptime]] struct CcDecl cc_target(AttrTarget *target) {
    struct CcDecl d = {AttrTargetType(target), AttrTargetMember(target)};
    if (AttrTargetKind(target) == ATTR_TARGET_FUNCTION)
        MacroErrorAt(0, "'%s': write a return value's checked attribute after "
                        "the '*'",
                     AttrTargetName(target));
    if (!d.type || TypeKind(d.type) != TK_PTR)
        MacroErrorAt(0, "'%s': a checked attribute needs a pointer",
                     AttrTargetName(target));
    return d;
}

[[cccc::comptime]] void cc_check_kind(AttrTarget *target) {
    struct CcDecl d = cc_target(target);
    if (cc_has(d, "single") + cc_has(d, "array") + cc_has(d, "ntarray") > 1)
        MacroErrorAt(0, "'%s': a pointer has one checked kind",
                     AttrTargetName(target));
    int base = TypeKind(TypeBase(d.type));
    if (cc_has(d, "ntarray") && (base == TK_STRUCT || base == TK_UNION ||
                                 base == TK_ARRAY))
        MacroErrorAt(0, "'%s': an ntarray's elements must be scalars",
                     AttrTargetName(target));
}

[[cccc::comptime]] void cc_check_bounds_attr(AttrTarget *target, Node *a,
                                             Node *b) {
    struct CcDecl d = cc_target(target);
    if (!cc_has(d, "array") && !cc_has(d, "ntarray"))
        MacroErrorAt(0, "'%s': bounds need [[cccc::array]] or "
                        "[[cccc::ntarray]]",
                     AttrTargetName(target));
    if (cc_has(d, "count") + cc_has(d, "byte_count") + cc_has(d, "bounds") > 1)
        MacroErrorAt(0, "'%s': a pointer has one bounds expression",
                     AttrTargetName(target));
    if (cc_has_effects(a) || (b && cc_has_effects(b)))
        MacroErrorAt(0, "'%s': a bounds expression cannot have side effects",
                     AttrTargetName(target));
}

[[cccc::comptime(attribute("single"))]] void
__cccc_attr_single(AttrTarget *target) {
    cc_check_kind(target);
}

[[cccc::comptime(attribute("array"))]] void
__cccc_attr_array(AttrTarget *target) {
    cc_check_kind(target);
}

[[cccc::comptime(attribute("ntarray"))]] void
__cccc_attr_ntarray(AttrTarget *target) {
    cc_check_kind(target);
}

[[cccc::comptime(attribute("count"))]] void
__cccc_attr_count(AttrTarget *target, Node *count) {
    cc_check_bounds_attr(target, count, 0);
}

[[cccc::comptime(attribute("byte_count"))]] void
__cccc_attr_byte_count(AttrTarget *target, Node *count) {
    cc_check_bounds_attr(target, count, 0);
}

[[cccc::comptime(attribute("bounds"))]] void
__cccc_attr_bounds(AttrTarget *target, Node *lo, Node *hi) {
    cc_check_bounds_attr(target, lo, hi);
}

// ---- The pass --------------------------------------------------------------

// The variable, member or call an address expression is computed from.
[[cccc::comptime]] Node *cc_root(Node *a) {
    for (;;) {
        int kind = NodeKind(a);
        if (kind == NK_CAST || kind == NK_ASSIGN)
            a = NodeLhs(a);
        else if (kind == NK_COMMA)
            a = NodeRhs(a);
        else if (kind == NK_ADD || kind == NK_SUB) {
            int left = TypeKind(NodeType(NodeLhs(a)));
            a        = left == TK_PTR || left == TK_ARRAY || left == TK_VLA
                           ? NodeLhs(a)
                           : NodeRhs(a);
        } else if (kind == NK_ADDR && NodeKind(NodeLhs(a)) == NK_DEREF)
            a = NodeLhs(NodeLhs(a));
        else
            return a;
    }
}

// The function `var` is a parameter of, looking outwards from `fn`, with its
// position; NULL if it is not a parameter.
[[cccc::comptime]] Obj *cc_param_owner(Obj *fn, Obj *var, int *index) {
    for (; fn; fn = FnParent(fn))
        for (int i = 0; i < FnParamCount(fn); i++)
            if (FnParamAt(fn, i) == var) {
                *index = i;
                return fn;
            }
    return 0;
}

// The declaration whose attributes bound `root`, if it has a checked kind.
[[cccc::comptime]] struct CcDecl cc_decl_of(Obj *fn, Node *root) {
    struct CcDecl d    = {0, 0};
    int    kind = NodeKind(root);
    if (kind == NK_VAR) {
        Obj *var = NodeVarObj(root);
        d.type   = ObjType(var);
        // A prototype's attributes are on the function type, not the local.
        int  i;
        Obj *owner = cc_param_owner(fn, var, &i);
        if (owner)
            d.type = TypeParamAt(ObjType(owner), i);
    } else if (kind == NK_MEMBER) {
        d.member = NodeMember(root);
        d.type   = MemberType(d.member);
    } else if (kind == NK_FUNCALL) {
        Type *callee = NodeType(NodeLhs(root));
        if (TypeKind(callee) == TK_PTR)
            callee = TypeBase(callee);
        d.type = TypeReturnType(callee);
    }
    if (d.type && !cc_kind(d))
        d.type = 0;
    return d;
}

// Whether accesses have a range to check against. An array without bounds has
// none, and is left alone.
[[cccc::comptime]] bool cc_ranged(struct CcDecl d) {
    return d.type && (cc_kind(d) != CCK_ARRAY || cc_has(d, "count") ||
                      cc_has(d, "byte_count") || cc_has(d, "bounds"));
}

// A copy of a bounds argument with its names bound at the point of the access.
[[cccc::comptime]] Node *cc_bind(Node *arg, struct CcScope *scope) {
    Node *copy  = CopyNode(arg);
    int   param = NodeParamIndex(copy);
    if (param >= 0) {
        ReplaceNode(copy, scope->args
                              ? CopyNode(scope->args[param])
                              : MakeParamRef(scope->fn,
                                             ObjName(FnParamAt(scope->fn,
                                                               param))));
    } else if (NodeSiblingName(copy)) {
        ReplaceNode(copy, MakeMember(CopyNode(scope->object),
                                     NodeSiblingName(copy)));
    } else {
        cc_bind_children(copy, scope);
    }
    return copy;
}

[[cccc::comptime]] void cc_bind_children(Node *n, struct CcScope *scope) {
    int count = NodeChildCount(n);
    for (int i = 0; i < count; i++) {
        Node *child = NodeChildAt(n, i);
        int   param = NodeParamIndex(child);
        if (param >= 0)
            ReplaceNode(child, scope->args
                                   ? CopyNode(scope->args[param])
                                   : MakeParamRef(scope->fn,
                                                  ObjName(FnParamAt(scope->fn,
                                                                    param))));
        else if (NodeSiblingName(child))
            ReplaceNode(child, MakeMember(CopyNode(scope->object),
                                          NodeSiblingName(child)));
        else
            cc_bind_children(child, scope);
    }
}

// Appends `step` to the expressions evaluated ahead of a check.
[[cccc::comptime]] Node *cc_then(Node *before, Node *step) {
    return before ? MakeComma(before, step) : step;
}

// Evaluates `n` once into a temporary and puts the temporary in its place.
[[cccc::comptime]] Node *cc_hoist(Node **before, Node *n) {
    Node *temp = MakeLocalVarUnique(TypeUnqualified(NodeType(n)));
    *before    = cc_then(*before, MakeAssign(temp, CopyNode(n)));
    ReplaceNode(n, CopyNode(temp));
    return temp;
}

// Makes `object` safe to evaluate again, hoisting what has side effects: the
// pointer a member chain starts at, not a copy of the struct it points to.
[[cccc::comptime]] void cc_once(Node **before, Node *object) {
    if (!cc_has_effects(object))
        return;
    Node *at = object;
    while (NodeKind(at) == NK_MEMBER)
        at = NodeLhs(at);
    cc_hoist(before, NodeKind(at) == NK_DEREF ? NodeLhs(at) : object);
}

// Whether two expressions are spelled the same and name the same things.
[[cccc::comptime]] bool cc_same(Node *a, Node *b) {
    int kind  = NodeKind(a);
    int count = NodeChildCount(a);
    if (kind != NodeKind(b) || count != NodeChildCount(b) ||
        kind == NK_FUNCALL || kind == NK_BLOCK_CALL)
        return false;
    if (kind == NK_VAR)
        return NodeVarObj(a) == NodeVarObj(b);
    if (kind == NK_MEMBER && NodeMember(a) != NodeMember(b))
        return false;
    if (kind == NK_NUM && NodeIntValue(a) != NodeIntValue(b))
        return false;
    for (int i = 0; i < count; i++)
        if (!cc_same(NodeChildAt(a, i), NodeChildAt(b, i)))
            return false;
    return true;
}

// Whether an assignment moves a pointer along from its own value, as `p += n`
// does, rather than giving it another one.
[[cccc::comptime]] bool cc_steps(Node *assign) {
    return cc_same(NodeLhs(assign), cc_root(NodeRhs(assign)));
}

// `x++` arrives as `(x += 1) - 1` behind commas that set up temporaries the
// bounds may read, so those run first. Nodes are moved, not copied: a copy of
// the setup would get temporaries of its own.
[[cccc::comptime]] void cc_lift_commas(Node **before, Node *a) {
    for (;;) {
        int kind = NodeKind(a);
        if (kind == NK_COMMA) {
            *before = cc_then(*before, NodeLhs(a));
            ReplaceNode(a, NodeRhs(a));
            continue;
        }
        // `*(p = q)` is checked against what `p` is once it holds `q`.
        if (kind == NK_ASSIGN && !cc_steps(a)) {
            cc_once(before, NodeLhs(a));
            *before = cc_then(*before,
                              MakeAssign(CopyNode(NodeLhs(a)), NodeRhs(a)));
            ReplaceNode(a, NodeLhs(a));
            return;
        }
        if (kind != NK_CAST && kind != NK_ASSIGN && kind != NK_ADD &&
            kind != NK_SUB)
            return;
        a = kind == NK_ADD && TypeKind(NodeType(NodeLhs(a))) != TK_PTR
                ? NodeRhs(a)
                : NodeLhs(a);
    }
}

// The bounds of one access: `*lo` and `*hi` are pointer expressions, evaluated
// after `*before` and ahead of the address, so `*p++` is measured from the old
// `p`.
[[cccc::comptime]] void cc_bounds(Obj *fn, Node *address, struct CcDecl d,
                                  bool copy, Node **before, Node **lo,
                                  Node **hi) {
    Node   *root  = cc_root(address);
    struct CcScope scope = {fn, 0, 0};
    Node   *self  = 0;
    Node   *args[127]; // C's minimum limit on arguments

    if (NodeKind(root) == NK_FUNCALL) {
        int n = CallArgCount(root);
        if (n > 127)
            MacroErrorAt(root, "too many arguments for return bounds");
        scope.args = args;
        for (int i = 0; i < n; i++)
            scope.args[i] = cc_hoist(before, CallArgAt(root, i));
        self = cc_hoist(before, root);
    } else if (NodeKind(root) == NK_MEMBER) {
        Node *object = NodeLhs(root);
        cc_once(before, object);
        scope.object = NodeLhs(root);
        self         = root;
    } else {
        int i;
        self = root;
        // A block or nested function reads an outer function's parameter.
        if (NodeKind(root) == NK_VAR &&
            cc_param_owner(fn, NodeVarObj(root), &i))
            scope.fn = cc_param_owner(fn, NodeVarObj(root), &i);
    }

    Node *base = MakeCast(CopyNode(self), d.type);
    if (cc_has(d, "bounds")) {
        *lo = cc_bind(cc_arg(d, "bounds", 0), &scope);
        *hi = cc_bind(cc_arg(d, "bounds", 1), &scope);
        return;
    }
    Node *count = 0;
    Node *elem  = MakeIntLiteral(1);
    if (cc_has(d, "count")) {
        count = cc_bind(cc_arg(d, "count", 0), &scope);
        elem  = MakeIntLiteral(TypeSize(TypeBase(d.type)));
    } else if (cc_has(d, "byte_count")) {
        count = cc_bind(cc_arg(d, "byte_count", 0), &scope);
    } else if (cc_kind(d) == CCK_SINGLE) {
        count = MakeIntLiteral(1);
        elem  = MakeIntLiteral(TypeSize(TypeBase(d.type)));
    } else if (cc_kind(d) == CCK_NTARRAY) {
        count = MakeIntLiteral(0); // only the terminator
    }
    *lo = base;
    *hi = Quote(copy ? "__cccc_copy_end((const void *)($1), $2, $3)"
                     : "__cccc_bounds_end((const void *)($1), $2, $3)",
                CopyNode(base), count, elem);
}

[[cccc::comptime]] struct CcCarry *cc_carry_of(struct CcFn *f, Node *root) {
    if (NodeKind(root) == NK_VAR)
        for (int i = 0; i < f->ncarry; i++)
            if (f->carry[i].var == NodeVarObj(root) && !f->carry[i].out)
                return &f->carry[i];
    return 0;
}

[[cccc::comptime]] bool cc_scalar(Type *ty) {
    int kind = TypeKind(ty);
    return kind != TK_STRUCT && kind != TK_UNION && kind != TK_ARRAY;
}

// Checks the address a dereference uses. A write into an ntarray is checked as
// a whole by cc_store; `widen` lets a read reach the terminator.
[[cccc::comptime]] void cc_check_deref(struct CcFn *f, Node *deref,
                                       bool widen) {
    Node           *address = NodeLhs(deref);
    Node           *root    = cc_root(address);
    struct CcDecl   d       = cc_decl_of(f->fn, root);
    struct CcCarry *carry   = cc_ranged(d) ? 0 : cc_carry_of(f, root);
    if (!cc_ranged(d) && !(carry && carry->rooted))
        return;
    Node *before = 0, *lo = 0, *hi = 0;
    cc_lift_commas(&before, address);
    widen    = widen && cc_scalar(NodeType(deref));
    int size = TypeSize(NodeType(deref));
    if (carry) {
        lo = CopyNode(carry->lo);
        hi = CopyNode(widen ? carry->end : carry->hi);
    } else {
        cc_bounds(f->fn, address, d, false, &before, &lo, &hi);
        if (widen && cc_kind(d) == CCK_NTARRAY)
            hi = Quote("(const void *)((const char *)($1) + $2)", hi,
                       MakeIntLiteral(TypeSize(TypeBase(d.type))));
    }
    Node *check = Quote(
        carry ? "({ const void *__cccc_lo = (const void *)($1); "
                "const void *__cccc_hi = (const void *)($2); "
                "__cccc_check_copy((const void *)($3), __cccc_lo, __cccc_hi, "
                "$4); })"
              : "({ const void *__cccc_lo = (const void *)($1); "
                "const void *__cccc_hi = (const void *)($2); "
                "__cccc_check_bounds((const void *)($3), __cccc_lo, "
                "__cccc_hi, $4); })",
        lo, hi, address, MakeIntLiteral(size > 0 ? size : 1));
    if (before)
        check = MakeComma(before, check);
    NodeSetLhs(deref, MakeCast(check, NodeType(address)));
}

// Whether a store through `root` must keep a terminator null.
[[cccc::comptime]] bool cc_guards_terminator(struct CcFn *f, Node *root) {
    struct CcDecl d = cc_decl_of(f->fn, root);
    if (cc_ranged(d))
        return cc_kind(d) == CCK_NTARRAY;
    struct CcCarry *carry = cc_carry_of(f, root);
    return carry && carry->rooted && carry->nt;
}

// `p[i] = v` through an ntarray: only a null may land on the terminator.
[[cccc::comptime]] void cc_store(struct CcFn *f, Node *assign) {
    Node           *deref   = NodeLhs(assign);
    Node           *address = NodeLhs(deref);
    Node           *root    = cc_root(address);
    struct CcDecl   d       = cc_decl_of(f->fn, root);
    struct CcCarry *carry   = cc_ranged(d) ? 0 : cc_carry_of(f, root);
    Node           *before = 0, *lo = 0, *hi = 0, *end = 0;
    cc_lift_commas(&before, address);
    if (carry) {
        lo  = CopyNode(carry->lo);
        hi  = CopyNode(carry->hi);
        end = CopyNode(carry->end);
    } else {
        cc_bounds(f->fn, address, d, false, &before, &lo, &hi);
        end = MakeIntLiteral(TypeSize(TypeBase(d.type)));
    }

    // `$5` is where a store may reach: a carried end, or the terminator's size
    // past the declared one. A carried range that is none has no terminator.
    Node *store = Quote(
        carry ? "({ const char *__cccc_lo = (const char *)($1); "
                "const char *__cccc_hi = (const char *)($2); "
                "$3 = __cccc_check_copy((const void *)($4), __cccc_lo, "
                "(const char *)($5), $6); "
                "$7 = $8; "
                "if (__cccc_lo <= __cccc_hi) "
                "__cccc_check_terminator((const void *)$3, $6, __cccc_hi, "
                "$7 != 0); "
                "*$3 = $7; })"
              : "({ const void *__cccc_lo = (const void *)($1); "
                "const char *__cccc_hi = (const char *)($2); "
                "$3 = __cccc_check_bounds((const void *)($4), __cccc_lo, "
                "__cccc_hi + $5, $6); "
                "$7 = $8; "
                "__cccc_check_terminator((const void *)$3, $6, __cccc_hi, "
                "$7 != 0); "
                "*$3 = $7; })",
        lo, hi, MakeLocalVarUnique(TypeUnqualified(NodeType(address))), address,
        end, MakeIntLiteral(TypeSize(NodeType(deref))),
        MakeLocalVarUnique(TypeUnqualified(NodeType(deref))), NodeRhs(assign));
    if (before)
        store = MakeComma(before, store);
    ReplaceNode(assign, store);
}

// ---- Plain locals ----------------------------------------------------------

// Whether `value` gives a range to the local it is assigned to.
[[cccc::comptime]] bool cc_roots(struct CcFn *f, Node *value, bool *nt) {
    Node         *root = cc_root(value);
    struct CcDecl d    = cc_decl_of(f->fn, root);
    if (cc_ranged(d)) {
        *nt = cc_kind(d) == CCK_NTARRAY;
        // Without bounds only the terminator is known to follow the pointer's
        // current value, which a copy taken now would not move with.
        return !*nt || cc_has(d, "count") || cc_has(d, "byte_count") ||
               cc_has(d, "bounds");
    }
    struct CcCarry *source = cc_carry_of(f, root);
    if (!source || !source->rooted)
        return false;
    *nt = source->nt;
    return true;
}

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
    int count = NodeChildCount(n);
    for (int i = 0; i < count; i++)
        cc_scan_escapes(f, NodeChildAt(n, i), in_asm || kind == NK_ASM);
}

// One round of following ranges from local to local.
[[cccc::comptime]] bool cc_scan_roots(struct CcFn *f, Node *n) {
    bool            changed = false, nt = false;
    struct CcCarry *carry   = cc_assigns(f, n);
    if (carry && cc_roots(f, NodeRhs(n), &nt)) {
        changed       = !carry->rooted || (nt && !carry->nt);
        carry->rooted = true;
        carry->nt     = carry->nt || nt;
    }
    int count = NodeChildCount(n);
    for (int i = 0; i < count; i++)
        if (cc_scan_roots(f, NodeChildAt(n, i)))
            changed = true;
    return changed;
}

[[cccc::comptime]] void cc_find_carries(struct CcFn *f) {
    for (int i = 0; i < FnLocalCount(f->fn); i++) {
        Obj  *var  = FnLocalAt(f->fn, i);
        Type *type = ObjType(var);
        struct CcDecl d = {type, 0};
        int   position;
        if (TypeKind(type) != TK_PTR || cc_kind(d) || ObjIsStatic(var) ||
            TypeIsVolatile(type) || TypeIsAtomic(type) || ObjIsCaptured(var) ||
            cc_param_owner(f->fn, var, &position))
            continue;
        f->carry[f->ncarry++] = (struct CcCarry){var};
    }
    cc_scan_escapes(f, FnBody(f->fn), false);
    while (cc_scan_roots(f, FnBody(f->fn)))
        ;
    Type *range = MakePointer(GetType("char"));
    for (int i = 0; i < f->ncarry; i++)
        if (f->carry[i].rooted && !f->carry[i].out) {
            f->carry[i].lo  = MakeLocalVarUnique(range);
            f->carry[i].hi  = MakeLocalVarUnique(range);
            f->carry[i].end = MakeLocalVarUnique(range);
        }
}

// Every range starts out as no range, ahead of the body.
[[cccc::comptime]] void cc_start_carries(struct CcFn *f) {
    Node *body = FnBody(f->fn);
    for (int i = 0; i < f->ncarry; i++) {
        struct CcCarry *carry = &f->carry[i];
        if (!carry->lo)
            continue;
        Node *start = Quote("$1 = (char *)1, $2 = 0, $3 = 0;",
                            CopyNode(carry->lo), CopyNode(carry->hi),
                            CopyNode(carry->end));
        NodeSetNext(start, NodeBody(body));
        NodeSetBody(body, start);
    }
}

// `q = v` also stores the range `v` comes with. Both are worked out before
// either is stored, since `v` may be read through `q`.
[[cccc::comptime]] void cc_assign_carry(struct CcFn *f, Node *assign,
                                        struct CcCarry *carry) {
    Node *value  = NodeRhs(assign);
    Node *before = 0, *lo = 0, *hi = 0, *end = 0;
    bool  nt     = false;
    if (cc_roots(f, value, &nt)) {
        cc_lift_commas(&before, value);
        Node           *root   = cc_root(value);
        struct CcDecl   d      = cc_decl_of(f->fn, root);
        struct CcCarry *source = cc_ranged(d) ? 0 : cc_carry_of(f, root);
        if (source) {
            lo  = CopyNode(source->lo);
            hi  = CopyNode(source->hi);
            end = CopyNode(source->end);
        } else {
            cc_bounds(f->fn, value, d, true, &before, &lo, &hi);
            // `bounds(lo, hi)` the wrong way round is empty, not unchecked.
            end = Quote("__cccc_copy_hi((const void *)($1), "
                        "(const void *)($2), $3)",
                        CopyNode(lo), CopyNode(hi),
                        MakeIntLiteral(nt ? TypeSize(TypeBase(d.type)) : 0));
            hi  = Quote("__cccc_copy_hi((const void *)($1), "
                        "(const void *)($2), 0)",
                        CopyNode(lo), hi);
        }
    } else {
        lo  = Quote("(char *)1");
        hi  = Quote("(char *)0");
        end = Quote("(char *)0");
    }
    Node *next = Quote(
        "({ char *__cccc_lo = (char *)($1); char *__cccc_hi = (char *)($2); "
        "char *__cccc_end = (char *)($3); $4 = $5; "
        "$6 = __cccc_lo; $7 = __cccc_hi; $8 = __cccc_end; $4; })",
        lo, hi, end, MakeLocalVarUnique(TypeUnqualified(NodeType(value))),
        value, CopyNode(carry->lo), CopyNode(carry->hi), CopyNode(carry->end));
    if (before)
        next = MakeComma(before, next);
    NodeSetRhs(assign, MakeCast(next, NodeType(value)));
}

// Pointer arithmetic on a [[cccc::single]] pointer.
[[cccc::comptime]] void cc_check_arithmetic(Obj *fn, Node *n) {
    if (TypeKind(NodeType(n)) != TK_PTR)
        return;
    Node *root = cc_root(n);
    if (cc_kind(cc_decl_of(fn, root)) == CCK_SINGLE)
        MacroErrorAt(n, "pointer arithmetic on a [[cccc::single]] pointer");
}

// How an lvalue is used: read or written, only addressed, or addressed to be
// updated in place.
#define CCU_ACCESS  0
#define CCU_ADDRESS 1
#define CCU_UPDATE  2

[[cccc::comptime]] void cc_walk(struct CcFn *f, Node *n, int use) {
    int kind = NodeKind(n);
    if (kind == NK_ADD || kind == NK_SUB)
        cc_check_arithmetic(f->fn, n);

    if (f->checks && kind == NK_ASSIGN && NodeKind(NodeLhs(n)) == NK_DEREF &&
        cc_scalar(NodeType(NodeLhs(n)))) {
        Node *address = NodeLhs(NodeLhs(n));
        if (cc_guards_terminator(f, cc_root(address))) {
            cc_walk(f, address, CCU_ACCESS);
            cc_walk(f, NodeRhs(n), CCU_ACCESS);
            cc_store(f, n);
            return;
        }
    }

    int inner = CCU_ACCESS;
    if (kind == NK_ADDR)
        inner = NodeIsRmwAddress(n) ? CCU_UPDATE : CCU_ADDRESS;
    else if (kind == NK_MEMBER)
        inner = use;
    int count = NodeChildCount(n);
    for (int i = 0; i < count; i++)
        cc_walk(f, NodeChildAt(n, i), inner);

    // An update stores through a temporary, so its address cannot reach an
    // ntarray's terminator.
    if (f->checks && kind == NK_DEREF && use != CCU_ADDRESS)
        cc_check_deref(f, n, use == CCU_ACCESS);
    struct CcCarry *carry = cc_assigns(f, n);
    if (carry && carry->lo)
        cc_assign_carry(f, n, carry);
}

[[cccc::comptime]] Node *__cccc_checked_pass(Obj *fn) {
    if (strncmp(ObjName(fn), "__cccc_", 7)) {
        const char *option = PluginOption("checked");
        struct CcFn f = {fn, 0, 0, !option || strcmp(option, "off")};
        f.carry = __builtin_alloca(FnLocalCount(fn) * sizeof *f.carry);
        if (f.checks)
            cc_find_carries(&f);
        cc_walk(&f, FnBody(fn), CCU_ACCESS);
        cc_start_carries(&f);
    }
    return 0;
}

// Called once per input that includes this.
[[cccc::comptime]] void __cccc_checked_install(void) {
    static bool installed;
    if (installed)
        return;
    installed = true;
    RegisterPass(PASS_FUNCTION, __cccc_reflect(__cccc_checked_pass));
}
__cccc_checked_install();

#endif // __CCCC_CHECKED_H
