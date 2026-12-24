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

// Bounds, access checks and where ranges come from. Part of <cccc/checked.h>.

#ifndef __CCCC_CHECKED_RANGES_H
#define __CCCC_CHECKED_RANGES_H

#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <cccc/reflection.h>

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
        else if (kind == NK_ADDR && cc_is_array(NodeType(NodeLhs(a))))
            a = NodeLhs(a); // `&array` points into what `array` does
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

[[cccc::comptime]] Node *cc_wrapped(Node *address);

// Whether any length in an array type is only known as it runs.
[[cccc::comptime]] bool cc_unsized(Type *type) {
    while (TypeKind(type) == TK_ARRAY)
        type = TypeBase(type);
    return TypeKind(type) == TK_VLA;
}

// The type of what is called. A parameter's bounds are on its function's type,
// which a prototype may have declared.
[[cccc::comptime]] Type *cc_target_type(Obj *fn, Node *target) {
    int i;
    if (NodeKind(target) == NK_VAR) {
        Obj *owner = cc_param_owner(fn, NodeVarObj(target), &i);
        if (owner)
            return TypeParamAt(ObjType(owner), i);
    } else if (NodeKind(target) == NK_DEREF) {
        Type *type = cc_target_type(fn, NodeLhs(target));
        if (TypeKind(type) == TK_PTR)
            return TypeBase(type);
    }
    return NodeType(target);
}

// The function or block type of a call.
[[cccc::comptime]] Type *cc_callee(Obj *fn, Node *call) {
    Type *callee = cc_target_type(fn, NodeLhs(call));
    return TypeKind(callee) == TK_PTR ? TypeBase(callee) : callee;
}

// The declaration whose attributes bound `root`, if it has a checked kind.
[[cccc::comptime]] struct CcDecl cc_decl_of(Obj *fn, Node *root) {
    struct CcDecl d    = {0, 0};
    int    kind = NodeKind(root);
    if (kind == NK_VAR) {
        Obj *var = NodeVarObj(root);
        d.type   = ObjType(var);
        d.sized  = d.type;
        // A prototype's attributes are on the function type, not the local.
        int  i;
        Obj *owner = cc_param_owner(fn, var, &i);
        if (owner)
            d.type = TypeParamAt(ObjType(owner), i);
    } else if (kind == NK_MEMBER) {
        d.member = NodeMember(root);
        d.type   = MemberType(d.member);
    } else if (cc_is_call(root)) {
        d.type = TypeReturnType(cc_callee(fn, root));
    } else if (kind == NK_DEREF) { // a row, or a pointer out of an array
        Type         *type    = NodeType(root);
        Node         *address = cc_wrapped(NodeLhs(root));
        struct CcDecl outer   = {0, 0};
        if (address)
            outer = cc_decl_of(fn, cc_root(address));
        if (cc_is_array(type)) {
            d.type = type;
            if (cc_array_decl(outer))
                d.inherit = cc_flags(outer) |
                            (cc_has(outer, "ntarray") ? CCF_NT : 0);
            // the rows a checked pointer points at, if they have a size
            else if (outer.type)
                d.inherit = CCF_ARRAY;
        } else if (TypeKind(type) == TK_PTR && address &&
                   (cc_is_array(NodeType(cc_root(address))) ||
                    cc_array_decl(outer))) {
            d.type = type;
        }
    }
    if (d.type && !cc_kind(d))
        d.type = 0;
    return d;
}

// Whether the size of `type` can be worked out from its lengths.
[[cccc::comptime]] bool cc_measurable(Type *type) {
    for (; cc_is_array(type); type = TypeBase(type))
        if (TypeKind(type) == TK_VLA &&
            (!TypeVlaLen(type) || cc_has_effects(TypeVlaLen(type))))
            return false;
    return true;
}

// Whether accesses have a range to check against. An array without bounds has
// none, and is left alone.
[[cccc::comptime]] bool cc_ranged(struct CcDecl d) {
    int kind = d.type ? cc_kind(d) : CCK_NONE;
    if (!kind || cc_unknown(d))
        return false;
    if (cc_has(d, "byte_count") || cc_has(d, "bounds"))
        return true;
    // `[*]` rows have no size to count in. A variable's own type has one.
    if (!d.sized && TypeKind(d.type) == TK_PTR &&
        !cc_measurable(TypeBase(d.type)))
        return false;
    if (cc_has(d, "count"))
        return true;
    if (cc_is_array(d.type))
        return TypeKind(d.type) == TK_VLA || TypeArrayLen(d.type) > 0;
    return kind != CCK_ARRAY || cc_param_bound(d);
}

// Whether two bounds arguments read the same: parameters by position, members
// by name.
[[cccc::comptime]] bool cc_same_arg(Node *a, Node *b) {
    if (!a || !b)
        return a == b;
    int param = NodeParamIndex(a);
    if (param >= 0 || NodeParamIndex(b) >= 0)
        return param == NodeParamIndex(b);
    const char *name = NodeSiblingName(a), *other = NodeSiblingName(b);
    if (name || other)
        return name && other && !strcmp(name, other);
    int kind = NodeKind(a);
    CC_CHILDREN(a, count, left);
    if (kind != NodeKind(b) || count != NodeChildCount(b))
        return false;
    if (kind == NK_VAR)
        return NodeVarObj(a) == NodeVarObj(b);
    if (kind == NK_MEMBER && NodeMember(a) != NodeMember(b))
        return false;
    if (kind == NK_NUM && NodeIntValue(a) != NodeIntValue(b))
        return false;
    CC_CHILDREN(b, same, right);
    for (int i = 0; i < same; i++)
        if (!cc_same_arg(left[i], right[i]))
            return false;
    return true;
}

// Whether two ranged declarations claim the same bounds.
[[cccc::comptime]] bool cc_same_bounds(struct CcDecl a, struct CcDecl b) {
    if (cc_kind(a) != cc_kind(b))
        return false;
    const char *names[3] = {"count", "byte_count", "bounds"};
    for (int i = 0; i < 3; i++) {
        if (cc_has(a, names[i]) != cc_has(b, names[i]))
            return false;
        for (int j = 0; cc_has(a, names[i]) && j < (i == 2 ? 2 : 1); j++)
            if (!cc_same_arg(cc_arg(a, names[i], j), cc_arg(b, names[i], j)))
                return false;
    }
    Node *x = cc_is_array(a.type) ? 0 : cc_param_bound(a);
    Node *y = cc_is_array(b.type) ? 0 : cc_param_bound(b);
    return cc_same_arg(x, y);
}

// ---- Function types --------------------------------------------------------

// The function type `type` is or points to, or the block type it is, or NULL.
[[cccc::comptime]] Type *cc_function_type(Type *type) {
    if (TypeKind(type) == TK_BLOCK)
        return type;
    if (TypeKind(type) == TK_PTR)
        type = TypeBase(type);
    return TypeKind(type) == TK_FUNC ? type : 0;
}

// Whether two function types declare different bounds for a parameter or the
// return value. A side that declares none agrees with any.
[[cccc::comptime]] bool cc_signatures_differ(Type *a, Type *b) {
    int n = TypeParamCount(a);
    if (TypeParamCount(b) < n)
        n = TypeParamCount(b);
    for (int i = -1; i < n; i++) {
        struct CcDecl x = {i < 0 ? TypeReturnType(a) : TypeParamAt(a, i), 0};
        struct CcDecl y = {i < 0 ? TypeReturnType(b) : TypeParamAt(b, i), 0};
        Type         *f = cc_function_type(x.type), *g = cc_function_type(y.type);
        if (f && g) {
            if (cc_signatures_differ(f, g))
                return true;
        } else if (TypeKind(x.type) == TK_PTR && TypeKind(y.type) == TK_PTR &&
                   cc_ranged(x) && cc_ranged(y) && !cc_same_bounds(x, y)) {
            return true;
        }
    }
    return false;
}

// Whether a function type declares any bounds.
[[cccc::comptime]] bool cc_signature_ranged(Type *type) {
    for (int i = -1; i < TypeParamCount(type); i++) {
        struct CcDecl d = {i < 0 ? TypeReturnType(type)
                                 : TypeParamAt(type, i), 0};
        Type *inner = cc_function_type(d.type);
        if (inner ? cc_signature_ranged(inner)
                  : TypeKind(d.type) == TK_PTR && cc_ranged(d))
            return true;
    }
    return false;
}

[[cccc::comptime]] Node *cc_bind(Node *arg, struct CcScope *scope);

// The struct whose members a member of `object` can name in its bounds: the
// one around it, if `object` is an anonymous member.
[[cccc::comptime]] Node *cc_enclosing(Node *object) {
    while (object && NodeKind(object) == NK_MEMBER) {
        const char *name = MemberName(NodeMember(object));
        if (name && *name)
            break;
        object = NodeLhs(object);
    }
    return object;
}

// The size of `type` in bytes. The lengths of a variable-length one are read
// where `scope` binds them: at a call, from the arguments.
[[cccc::comptime]] Node *cc_sizeof(Type *type, struct CcScope *scope) {
    if (!cc_unsized(type))
        return MakeIntLiteral(TypeSize(type));
    return Quote("(long long)($1) * ($2)", cc_bind(TypeVlaLen(type), scope),
                 cc_sizeof(TypeBase(type), scope));
}

// Whether `type` is a pointer to variable-length rows.
[[cccc::comptime]] bool cc_row_pointer(Type *type) {
    return TypeKind(type) == TK_PTR && cc_unsized(TypeBase(type));
}

// Whether `n` moves a pointer to variable-length rows.
[[cccc::comptime]] bool cc_row_step(Node *n) {
    int kind = NodeKind(n);
    if (kind != NK_ADD && kind != NK_SUB)
        return false;
    return cc_row_pointer(NodeType(NodeLhs(n))) &&
           NodeKind(cc_uncast(NodeRhs(n))) == NK_MUL;
}

// The step was parsed where the parameters have no sizes: it is taken again
// from the bound pointer, by the row's length.
[[cccc::comptime]] void cc_bind_step(Node *n, struct CcScope *scope) {
    Type *row  = TypeBase(NodeType(NodeLhs(n)));
    bool  add  = NodeKind(n) == NK_ADD;
    Node *from = NodeLhs(n);
    // The cast to its own type that typing adds would keep the unsized rows.
    while (NodeKind(from) == NK_CAST && cc_row_pointer(NodeType(NodeLhs(from))))
        from = NodeLhs(from);
    Node *base  = cc_bind(from, scope);
    Node *index = cc_bind(NodeLhs(cc_uncast(NodeRhs(n))), scope);
    if (scope->args) // the argument's own type need not have the callee's rows
        ReplaceNode(n, Quote(add ? "(char *)($1) + ($2) * ($3)"
                                 : "(char *)($1) - ($2) * ($3)",
                             base, index, cc_sizeof(row, scope)));
    else
        ReplaceNode(n, Quote(add ? "($1) + ($2)" : "($1) - ($2)", base, index));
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
    } else if (cc_row_step(copy)) {
        cc_bind_step(copy, scope);
    } else {
        cc_bind_children(copy, scope);
    }
    return copy;
}

[[cccc::comptime]] void cc_bind_children(Node *n, struct CcScope *scope) {
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++) {
        Node *child = kid[i];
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
        else if (cc_row_step(child))
            cc_bind_step(child, scope);
        else
            cc_bind_children(child, scope);
    }
}

// The contents of `n` in a node of their own, so that `n` can be rebuilt around
// them. CopyNode would give the copy its own version of each temporary it sets.
[[cccc::comptime]] Node *cc_move(Node *n) {
    Node *moved = MakeIntLiteral(0);
    ReplaceNode(moved, n);
    return moved;
}

// Appends `step` to the expressions evaluated ahead of a check.
[[cccc::comptime]] Node *cc_then(Node *before, Node *step) {
    return before ? MakeComma(before, step) : step;
}

// Evaluates `n` once into a temporary and puts the temporary in its place.
[[cccc::comptime]] Node *cc_hoist(Node **before, Node *n) {
    Node *temp = MakeLocalVarUnique(TypeUnqualified(NodeType(n)));
    *before    = cc_then(*before, MakeAssign(temp, cc_move(n)));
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
    cc_hoist(before, NodeKind(at) == NK_DEREF ? NodeLhs(at) : at);
}

// A pointer as it was before its access was checked, or as it is.
[[cccc::comptime]] Node *cc_bare(Node *pointer) {
    Node *n = cc_wrapped(pointer);
    return n ? n : pointer;
}

// Whether two expressions are spelled the same and name the same things.
[[cccc::comptime]] bool cc_same(Node *a, Node *b) {
    int kind  = NodeKind(a);
    CC_CHILDREN(a, count, left);
    if (kind != NodeKind(b) || count != NodeChildCount(b) ||
        kind == NK_FUNCALL || kind == NK_BLOCK_CALL)
        return false;
    if (kind == NK_VAR)
        return NodeVarObj(a) == NodeVarObj(b);
    if (kind == NK_MEMBER && NodeMember(a) != NodeMember(b))
        return false;
    if (kind == NK_NUM && NodeIntValue(a) != NodeIntValue(b))
        return false;
    CC_CHILDREN(b, same, right);
    if (kind == NK_DEREF) {
        left[0]  = cc_bare(left[0]);
        right[0] = cc_bare(right[0]);
    }
    for (int i = 0; i < same; i++)
        if (!cc_same(left[i], right[i]))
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

// The range `d` declares for the pointer or array `self`. A `copy` of a pointer
// does not trap on a count that is not a range.
[[cccc::comptime]] void cc_range(struct CcDecl d, Node *self,
                                 struct CcScope *scope, bool copy, Node **lo,
                                 Node **hi) {
    bool  array = cc_is_array(d.type);
    // A parameter's prototype type has no lengths: measure the variable's own,
    // unless the call binds them.
    Type *own = scope->args || !d.sized ? d.type : d.sized;
    Node *base =
        cc_unsized(TypeBase(own))
            ? MakeCast(CopyNode(self), MakePointer(GetType("char")))
            : MakeCast(CopyNode(self),
                       array ? MakePointer(TypeBase(d.type)) : d.type);
    if (cc_has(d, "bounds")) {
        *lo = cc_bind(cc_arg(d, "bounds", 0), scope);
        *hi = cc_bind(cc_arg(d, "bounds", 1), scope);
        return;
    }
    Node *count = 0;
    Node *elem  = MakeIntLiteral(1);
    // The terminator's slot is past the end of an ntarray.
    bool nt = cc_kind(d) == CCK_NTARRAY;
    if (cc_has(d, "count")) {
        count = cc_bind(cc_arg(d, "count", 0), scope);
        elem  = cc_sizeof(TypeBase(own), scope);
    } else if (cc_has(d, "byte_count")) {
        count = cc_bind(cc_arg(d, "byte_count", 0), scope);
    } else if (cc_kind(d) == CCK_SINGLE) {
        count = MakeIntLiteral(1);
        elem  = cc_sizeof(TypeBase(own), scope);
    } else if (array) { // in bytes; `self` may predate the length
        count = cc_sizeof(own, scope);
        if (nt)
            count = Quote("(long long)($1) - ($2)", count,
                          cc_sizeof(TypeBase(own), scope));
    } else if (cc_param_bound(d)) {
        count = cc_bind(cc_param_bound(d), scope);
        if (nt)
            count = Quote("(long long)($1) - 1", count);
        elem = cc_sizeof(TypeBase(own), scope);
    } else if (nt) {
        count = MakeIntLiteral(0); // only the terminator
    }
    *lo = base;
    *hi = Quote(copy ? "__cccc_copy_end((const void *)($1), $2, $3)"
                     : "__cccc_bounds_end((const void *)($1), $2, $3)",
                CopyNode(base), count, elem);
}

// Keeps a row's bounds inside [first, last), or `past` for a read.
[[cccc::comptime]] void cc_clip(Node *lo, Node **hi, Node **wide, Node *first,
                                Node *last, Node *past) {
    const char *clip = "__cccc_row_clip((const void *)($1), "
                       "(const void *)($2), (const void *)($3), "
                       "(const void *)($4))";
    *hi   = Quote(clip, CopyNode(lo), *hi, CopyNode(first), CopyNode(last));
    *wide = Quote(clip, CopyNode(lo), *wide, CopyNode(first), CopyNode(past));
}

// What the rows `root` is one of are reached from, or `root` itself.
[[cccc::comptime]] Node *cc_row_base(Node *root) {
    while (NodeKind(root) == NK_DEREF && cc_is_array(NodeType(root))) {
        Node *under = cc_wrapped(NodeLhs(root));
        if (!under)
            break;
        root = cc_root(under);
    }
    return root;
}

[[cccc::comptime]] struct CcKept *cc_kept_of(struct CcFn *f, Node *slot);
[[cccc::comptime]] void cc_clip_kept(struct CcFn *f, struct CcKept *kept,
                                     Node *slot, Node **before, Node *lo,
                                     Node **hi, Node **wide);

// The bounds of one access: `*lo` and `*hi` are pointer expressions, evaluated
// after `*before` and ahead of the address, so `*p++` is measured from the old
// `p`. `*wide` is where a read may reach: past an ntarray's terminator.

[[cccc::comptime]] void cc_bounds(struct CcFn *f, Node *address,
                                  struct CcDecl d,
                                  bool copy, Node **before, Node **lo,
                                  Node **hi, Node **wide) {
    Obj    *fn    = f->fn;
    Node   *root  = cc_root(address);
    struct CcScope scope = {fn, 0, 0};
    Node   *self  = 0;
    Node   *first = 0, *last = 0, *end = 0; // the array a row is in
    Node   *args[127]; // C's minimum limit on arguments
    struct CcKept *kept = cc_kept_of(f, root); // before it is rearranged

    if (cc_is_call(root)) {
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
        scope.object = cc_enclosing(NodeLhs(root));
        self         = root;
    } else if (NodeKind(root) == NK_DEREF && !cc_is_array(d.type)) {
        // A pointer out of an array, read once. Its sibling names are members
        // of the struct the array is in.
        Node *inner = cc_wrapped(NodeLhs(root));
        Node *at    = inner ? cc_root(inner) : 0;
        if (at && NodeKind(at) == NK_MEMBER) {
            cc_once(before, NodeLhs(at));
            scope.object = cc_enclosing(NodeLhs(at));
        }
        self = cc_hoist(before, root);
    } else if (NodeKind(root) == NK_DEREF) {
        // A row is inside the array it is a row of. Its temporaries come first:
        // they are what this level's address reads.
        // The row below may already hold its own check.
        Node         *under = cc_wrapped(NodeLhs(root));
        Node         *from  = cc_root(under ? under : NodeLhs(root));
        struct CcDecl outer = cc_decl_of(fn, from);
        if (cc_ranged(outer)) {
            cc_bounds(f, from, outer, copy, before, &first, &last, &end);
        }
        if (cc_has_effects(NodeLhs(root)))
            cc_hoist(before, NodeLhs(root));
        self = root;
    } else {
        int i;
        self = root;
        // A block or nested function reads an outer function's parameter.
        if (NodeKind(root) == NK_VAR &&
            cc_param_owner(fn, NodeVarObj(root), &i))
            scope.fn = cc_param_owner(fn, NodeVarObj(root), &i);
    }

    cc_range(d, self, &scope, copy, lo, hi);
    Type *own = scope.args || !d.sized ? d.type : d.sized;
    *wide     = cc_kind(d) == CCK_NTARRAY
                    ? Quote("(const void *)((const char *)($1) + ($2))",
                            CopyNode(*hi),
                            cc_sizeof(TypeBase(own), &scope))
                    : CopyNode(*hi);
    if (kept)
        cc_clip_kept(f, kept, self, before, *lo, hi, wide);
    if (first)
    {
        const char *valid = "__cccc_copy_hi((const void *)($1), "
                            "(const void *)($2), 0)";
        cc_clip(*lo, hi, wide, first, Quote(valid, CopyNode(first), last),
                Quote(valid, CopyNode(first), end));
    }
}

// Whether the `size` bytes at `address` are inside a checked array for any run:
// constants lead there from a variable.
[[cccc::comptime]] bool cc_constant_inside(struct CcFn *f, Node *address,
                                           long size) {
    Node *n      = cc_uncast(address);
    long  offset = 0;
    if (NodeKind(n) == NK_ADD && cc_constant(NodeRhs(n), &offset))
        n = cc_uncast(NodeLhs(n));
    Type *type = NodeType(n);
    if (TypeKind(type) != TK_ARRAY || TypeArrayLen(type) <= 0)
        return false;
    long limit = TypeSize(type);
    if (cc_kind(cc_decl_of(f->fn, n)) == CCK_NTARRAY)
        limit -= TypeSize(TypeBase(type));
    if (offset < 0 || offset + size > limit)
        return false;
    if (NodeKind(n) == NK_DEREF)
        return cc_constant_inside(f, NodeLhs(n), TypeSize(type));
    if (cc_stretches(n))
        return false;
    while (NodeKind(n) == NK_MEMBER) // a pointer to the struct may be null
        n = NodeLhs(n);
    return NodeKind(n) == NK_VAR;
}

[[cccc::comptime]] struct CcCarry *cc_carry_of(struct CcFn *f, Node *root) {
    int i = NodeKind(root) == NK_VAR
                ? cc_map_get(&f->carried, NodeVarObj(root))
                : 0;
    return i && !f->carry[i - 1].out ? &f->carry[i - 1] : 0;
}

// The carried pointer the row `root` is reached from, or NULL.
[[cccc::comptime]] struct CcCarry *cc_row_carry(struct CcFn *f, Node *root) {
    Node           *under = cc_row_base(root);
    struct CcCarry *carry = under != root ? cc_carry_of(f, under) : 0;
    return carry && (carry->from & CCR_ACCESS) ? carry : 0;
}

// The range of the row `root`: what `carry` has, narrowed to the row and to the
// rows it is part of.
[[cccc::comptime]] void cc_carried_row(Node *root, struct CcCarry *carry,
                                       Node **before, Node **lo, Node **hi,
                                       Node **end) {
    Node *row[8];
    int   rows = 0;
    for (Node *at = root; rows < 8 && NodeKind(at) == NK_DEREF &&
                          cc_is_array(NodeType(at));
         at = cc_root(cc_wrapped(NodeLhs(at))))
        row[rows++] = at;
    // Outermost first, as each address is computed from the one before it.
    for (int i = rows - 1; i >= 0; i--)
        if (cc_has_effects(NodeLhs(row[i])))
            cc_hoist(before, NodeLhs(row[i]));
    Type *type = MakePointer(GetType("char"));
    *lo        = MakeLocalVarUnique(type);
    *hi        = MakeLocalVarUnique(type);
    *end       = MakeLocalVarUnique(type);
    *before    = cc_then(*before,
                         Quote("($1 = $2, $3 = $4, $5 = $6)", CopyNode(*lo),
                               CopyNode(carry->lo), CopyNode(*hi),
                               CopyNode(carry->hi), CopyNode(*end),
                               CopyNode(carry->end)));
    for (int i = rows - 1; i >= 0; i--) {
        Type *held = NodeType(row[i]);
        struct CcScope scope = {0, 0, 0};
        Node          *size  = cc_sizeof(held, &scope);
        Node *slot = !i && carry->slot ? CopyNode(carry->slot)
                                       : MakeIntLiteral(0);
        *before = cc_then(
            *before,
            Quote("__cccc_row_within((const char **)&$1, (const char **)&$2, "
                  "(const char **)&$3, (const char *)($4), "
                  "(const char *)($5) + $6, $7)",
                  CopyNode(*lo), CopyNode(*hi), CopyNode(*end),
                  CopyNode(row[i]), CopyNode(row[i]), size, slot));
    }
}

// ---- Unbounded strings -----------------------------------------------------

// An `@ntarray` pointer nothing gives a length.
[[cccc::comptime]] bool cc_open_string(struct CcDecl d) {
    return d.type && TypeKind(d.type) == TK_PTR && cc_kind(d) == CCK_NTARRAY &&
           !cc_is_array(TypeBase(d.type)) && !cc_has(d, "count") &&
           !cc_has(d, "byte_count") && !cc_has(d, "bounds") &&
           !cc_param_bound(d);
}

// The remembered scan of the string `root` points to, or NULL.
[[cccc::comptime]] struct CcSeen *cc_seen_of(struct CcFn *f, Node *root);

// Where a scan is kept, as the argument a helper takes.
[[cccc::comptime]] Node *cc_scan_of(struct CcFn *f, struct CcSeen *seen);

// The check of `size` bytes at `at` in the string that starts at `base`.
[[cccc::comptime]] Node *cc_string_check(struct CcFn *f,
                                         struct CcSeen *seen, Node *at,
                                         Node *base, Node *size, Node *elem,
                                         bool own) {
    return Quote("__cccc_check_string((const void *)($1), "
                 "(const void *)($2), $3, $4, $5, $6)",
                 CopyNode(at), CopyNode(base), size, elem, cc_scan_of(f, seen),
                 MakeIntLiteral(own));
}

// `*at = value` in the string that starts at `base`: only a null may replace
// its terminator.
[[cccc::comptime]] Node *cc_string_store(struct CcFn *f,
                                         struct CcSeen *seen, Node *at,
                                         Node *value, Node *base, int size,
                                         Node *elem) {
    Node *check = cc_string_check(f, seen, at, base, MakeIntLiteral(size),
                                  CopyNode(elem), false);
    return Quote("({ $1 = $2; "
                 "__cccc_check_terminator((const void *)$1, $3, "
                 "__cccc_string_end((const void *)$1, (const void *)($4), $3, "
                 "$5), $6 != 0); "
                 "*$1 = $6; })",
                 CopyNode(at), check, MakeIntLiteral(size), CopyNode(base),
                 elem, CopyNode(value));
}

[[cccc::comptime]] bool cc_scalar(Type *ty) {
    int kind = TypeKind(ty);
    return kind != TK_STRUCT && kind != TK_UNION && kind != TK_ARRAY;
}

// The check of `size` bytes at `address` as one call, or NULL if anything it
// reads has effects. It needs no locals, of which a host compiler that is not
// optimising is slow to handle thousands.
[[cccc::comptime]] Node *cc_plain_check(Node *address, Node *lo, Node *hi,
                                        int size) {
    if (cc_has_effects(address) || cc_has_effects(lo))
        return 0;
    if (!cc_has_effects(hi))
        return Quote("__cccc_check_bounds((const void *)($1), "
                     "(const void *)($2), (const void *)($3), $4)",
                     address, lo, hi, MakeIntLiteral(size));
    Node *end = cc_uncast(hi);
    if (!cc_calls(end, "__cccc_bounds_end") ||
        cc_has_effects(CallArgAt(end, 1)) || cc_has_effects(CallArgAt(end, 2)))
        return 0;
    return Quote("__cccc_check_count((const void *)($1), (const void *)($2), "
                 "$3, $4, $5)",
                 address, lo, CopyNode(CallArgAt(end, 1)),
                 CopyNode(CallArgAt(end, 2)), MakeIntLiteral(size));
}

// Checks the address a dereference uses. A write into an ntarray is checked as
// a whole by cc_store; `widen` lets a read reach the terminator.
[[cccc::comptime]] void cc_check_deref(struct CcFn *f, Node *deref,
                                       bool widen) {
    Node           *address = NodeLhs(deref);
    Node           *root    = cc_root(address);
    struct CcDecl   d       = cc_decl_of(f->fn, root);
    struct CcCarry *carry   = cc_ranged(d) ? 0 : cc_carry_of(f, root);
    if (carry && !(carry->from & (CCR_ACCESS | CCR_STRING)))
        carry = 0;
    bool open = cc_open_string(d), held = carry && carry->selem;
    struct CcSeen *seen = open || held ? cc_seen_of(f, root) : 0;
    // Rows reached through a plain pointer stay inside what it was given.
    struct CcCarry *rows = cc_row_carry(f, root);
    if (!cc_ranged(d) && !carry && !rows)
        return;
    bool array = cc_is_array(NodeType(deref));
    // A row of a checked array is checked where its elements are accessed.
    if (array &&
        cc_array_decl(cc_decl_of(f->fn, cc_row_base(root))))
        return;
    // A row reached through a pointer is checked here, as it may be passed on
    // unaccessed. It may be one past the last, but not a row of that one.
    bool row  = array && cc_row_base(root) == root;
    int  size = row ? 0 : TypeSize(NodeType(deref));
    // An update in place may not be of a terminator, even the first element.
    bool own = !(widen && cc_scalar(NodeType(deref)));
    if (!((open || held) && own) && cc_constant_inside(f, address, size))
        return;
    Node *before = 0, *lo = 0, *hi = 0;
    cc_lift_commas(&before, address);
    // An ntarray's end row is past its terminator.
    widen     = row || (widen && cc_scalar(NodeType(deref)));
    bool copy = !cc_ranged(d); // the range is a carried one
    if (!copy) {
        Node *wide = 0;
        cc_bounds(f, address, d, false, &before, &lo, &hi, &wide);
        if (rows)
            cc_clip(lo, &hi, &wide, rows->lo, rows->hi, rows->end);
        if (widen)
            hi = wide;
    } else if (!(carry && carry->lo) && !rows) {
        // It holds no range but a string's.
    } else if (rows) {
        Node *end = 0;
        cc_carried_row(cc_root(address), rows, &before, &lo, &hi, &end);
        if (widen)
            hi = end;
    } else {
        lo = CopyNode(carry->lo);
        hi = CopyNode(widen ? carry->end : carry->hi);
    }
    if (open) {
        Node *base = MakeLocalVarUnique(TypeUnqualified(NodeType(address)));
        Node *at   = MakeLocalVarUnique(TypeUnqualified(NodeType(address)));
        Node *next = MakeAssign(base, Quote("$1", lo));
        next       = MakeComma(next, MakeAssign(at, address));
        next       = MakeComma(
            next, cc_string_check(f, seen, at, base,
                                  MakeIntLiteral(size > 0 ? size : 1),
                                  MakeIntLiteral(TypeSize(TypeBase(d.type))),
                                  own));
        if (before)
            next = MakeComma(before, next);
        NodeSetLhs(deref, MakeCast(next, NodeType(address)));
        return;
    }
    // A local that may hold a string, or a counted range, says which.
    Node *at = 0, *first = 0;
    if (held) {
        at      = MakeLocalVarUnique(TypeUnqualified(NodeType(address)));
        first   = MakeAssign(at, address);
        address = CopyNode(at);
    }
    // A variable-length row has its size from its lengths.
    bool  sized = row || !cc_unsized(NodeType(deref));
    int   bytes = size > 0 || row ? size : 1;
    Node *check = !lo ? CopyNode(at) : 0;
    if (!check && !copy && sized)
        check = cc_plain_check(address, lo, hi, bytes);
    if (!check)
        check = Quote(
            copy ? "({ const void *__cccc_lo = (const void *)($1); "
                   "const void *__cccc_hi = (const void *)($2); "
                   "__cccc_check_copy((const void *)($3), __cccc_lo, "
                   "__cccc_hi, $4); })"
                 : "({ const void *__cccc_lo = (const void *)($1); "
                   "const void *__cccc_hi = (const void *)($2); "
                   "__cccc_check_bounds((const void *)($3), __cccc_lo, "
                   "__cccc_hi, $4); })",
            lo, hi, address,
            sized ? MakeIntLiteral(bytes)
                  : cc_sizeof(NodeType(deref),
                              &(struct CcScope){f->fn, 0, 0}));
    if (held) {
        Node *string = cc_string_check(f, seen, at, carry->sbase,
                                       MakeIntLiteral(size > 0 ? size : 1),
                                       CopyNode(carry->selem), own);
        check = Quote("($1 ? (const void *)($2) : (const void *)($3))",
                      CopyNode(carry->selem), string, check);
        check = MakeComma(first, check);
    }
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
    if (!carry)
        carry = cc_row_carry(f, root);
    return carry && (((carry->from & CCR_ACCESS) &&
                      (carry->nt || carry->slot)) ||
                     (carry->from & CCR_STRING));
}

// Whether `root` may point into an unbounded string.
[[cccc::comptime]] bool cc_may_be_open(struct CcFn *f, Node *root) {
    struct CcDecl d = cc_decl_of(f->fn, root);
    if (cc_ranged(d))
        return cc_open_string(d);
    struct CcCarry *carry = cc_carry_of(f, root);
    return carry && carry->selem;
}

// `p[i] = v` through an ntarray: only a null may land on the terminator.
// Gives back the locals that then hold the address and the value.
[[cccc::comptime]] void cc_store(struct CcFn *f, Node *assign, Node **where,
                                 Node **what) {
    Node           *deref   = NodeLhs(assign);
    Node           *address = NodeLhs(deref);
    Node           *root    = cc_root(address);
    struct CcDecl   d       = cc_decl_of(f->fn, root);
    struct CcCarry *carry   = cc_ranged(d) ? 0 : cc_carry_of(f, root);
    if (carry && !(carry->from & (CCR_ACCESS | CCR_STRING)))
        carry = 0;
    bool  open = cc_open_string(d), held = carry && carry->selem;
    struct CcSeen *seen = open || held ? cc_seen_of(f, root) : 0;
    int   size = TypeSize(NodeType(deref));
    Node *before = 0, *lo = 0, *hi = 0, *end = 0;
    cc_lift_commas(&before, address);
    struct CcCarry *rows = cc_row_carry(f, cc_root(address));
    bool            copy = !cc_ranged(d); // the range is a carried one
    Node *at = 0, *value = 0, *first = 0;
    if (open) {
        Node *wide = 0;
        cc_bounds(f, address, d, false, &before, &lo, &hi, &wide);
    }
    at     = MakeLocalVarUnique(TypeUnqualified(NodeType(address)));
    value  = MakeLocalVarUnique(TypeUnqualified(NodeType(deref)));
    *where = at;
    *what  = value;
    if (open || held) {
        first   = MakeAssign(at, address);
        address = CopyNode(at);
    }
    if (open) {
        Node *base = MakeLocalVarUnique(TypeUnqualified(NodeType(at)));
        Node *next = MakeAssign(base, Quote("$1", lo));
        next       = MakeComma(next, first);
        next       = MakeComma(next, MakeAssign(value, NodeRhs(assign)));
        next       = MakeComma(
            next, cc_string_store(f, seen, at, value, base, size,
                                  MakeIntLiteral(TypeSize(TypeBase(d.type)))));
        ReplaceNode(assign, before ? MakeComma(before, next) : next);
        return;
    }
    if (held && !carry->lo) {
        // Nothing but a string is checked.
    } else if (copy && rows) {
        cc_carried_row(cc_root(address), rows, &before, &lo, &hi, &end);
    } else if (copy) {
        lo  = CopyNode(carry->lo);
        hi  = CopyNode(carry->hi);
        end = CopyNode(carry->end);
    } else {
        Node *wide = 0;
        cc_bounds(f, address, d, false, &before, &lo, &hi, &wide);
        if (rows)
            cc_clip(lo, &hi, &wide, rows->lo, rows->hi, rows->end);
        end = Quote("(long)((const char *)($1) - (const char *)($2))", wide,
                    CopyNode(hi));
    }

    // `$5` is where a store may reach: a carried end, or the terminator's size
    // past the declared one. A carried range that is none has no terminator.
    Node *stored = held ? CopyNode(value) : NodeRhs(assign);
    Node *store = held && !carry->lo
                      ? Quote("(*$1 = $2)", CopyNode(at), stored)
                      : Quote(
        copy ? "({ const char *__cccc_lo = (const char *)($1); "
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
        lo, hi, CopyNode(at), address, end, MakeIntLiteral(size),
        CopyNode(value), stored);
    if (held) {
        Node *string = cc_string_store(f, seen, at, value, carry->sbase, size,
                                       CopyNode(carry->selem));
        store = MakeCond(CopyNode(carry->selem), string, store);
        store = MakeComma(MakeAssign(value, NodeRhs(assign)), store);
        store = MakeComma(first, store);
    }
    if (before)
        store = MakeComma(before, store);
    ReplaceNode(assign, store);
}

[[cccc::comptime]] struct CcDecl cc_stored(struct CcFn *f, Node *lvalue);

// ---- Ranges ----------------------------------------------------------------

// Whether `at`, an array, may be longer than it is declared: the last member
// of a struct, or any member of a union, reached through a pointer.
[[cccc::comptime]] bool cc_stretches(Node *at) {
    bool tail = true;
    while (NodeKind(at) == NK_MEMBER) {
        Node *object = NodeLhs(at);
        Type *type   = NodeType(object);
        if (TypeKind(type) == TK_STRUCT &&
            MemberOffset(NodeMember(at)) !=
                MemberOffset(StructMemberAt(type,
                                            StructMemberCount(type) - 1)))
            tail = false;
        at = object;
    }
    if (!tail || NodeKind(at) != NK_DEREF)
        return false;
    int kind = TypeKind(NodeType(cc_root(NodeLhs(at))));
    return kind != TK_ARRAY && kind != TK_VLA;
}

// A struct whose last member is a flexible array.
[[cccc::comptime]] bool cc_flexible(Type *type) {
    if (TypeKind(type) != TK_STRUCT || !StructMemberCount(type))
        return false;
    Type *last = MemberType(StructMemberAt(type, StructMemberCount(type) - 1));
    return TypeKind(last) == TK_ARRAY && TypeArrayLen(last) <= 0;
}

// Whether `var` is a local of the function, or of one around it.
[[cccc::comptime]] bool cc_is_local(struct CcFn *f, Obj *var) {
    return cc_map_get(&f->locals, var) != 0;
}

// Whether an object of `type` is `sizeof` it.
[[cccc::comptime]] bool cc_known_size(Obj *obj, Type *type) {
    return !ObjIsFunction(obj) && TypeSize(type) > 0 && !cc_flexible(type);
}

// Whether all of `var`, a variable, is known to be `sizeof` it.
[[cccc::comptime]] bool cc_sizable(struct CcFn *f, Node *var) {
    Obj *obj = NodeVarObj(var);
    return cc_known_size(obj, NodeType(var)) &&
           (ObjIsDefinition(obj) || cc_is_local(f, obj));
}

// The object of known size `root` is the address of, or NULL.
[[cccc::comptime]] Node *cc_object(struct CcFn *f, Node *root) {
    int kind = NodeKind(root);
    if (kind == NK_ADDR) {
        Node *var = NodeLhs(root);
        return NodeKind(var) == NK_VAR && cc_sizable(f, var) ? var : 0;
    }
    Type *type = NodeType(root);
    // A variable-length array's placeholder size is not zero either.
    if (!cc_is_array(type) || TypeSize(type) <= 0)
        return 0;
    if (kind == NK_VAR)
        return root;
    if (kind == NK_MEMBER)
        return cc_stretches(root) ? 0 : root;
    if (kind == NK_DEREF) // a row
        return cc_object(f, cc_root(NodeLhs(root))) ? root : 0;
    return 0;
}

// Where `object`, a variable or a part of one, ends.
[[cccc::comptime]] Node *cc_object_end(struct CcFn *f, Node *object) {
    struct CcScope scope = {f->fn, 0, 0};
    return Quote("(char *)&($1) + ($2)", CopyNode(object),
                 cc_sizeof(NodeType(object), &scope));
}

// The pointer `address` was before its access was wrapped in a check, or NULL.
// It is for reading declarations: it may have side effects.
[[cccc::comptime]] Node *cc_wrapped(Node *address) {
    Node *n = address;
    while (NodeKind(n) == NK_CAST)
        n = NodeLhs(n);
    // A check may follow the temporaries it needs.
    while (NodeKind(n) == NK_COMMA || NodeKind(n) == NK_CAST)
        n = NodeKind(n) == NK_COMMA ? NodeRhs(n) : NodeLhs(n);
    bool plain = cc_calls(n, "__cccc_check_bounds") ||
                 cc_calls(n, "__cccc_check_count");
    if (!plain && NodeKind(n) != NK_STMT_EXPR) {
        Node *outer = address;
        while (NodeKind(outer) == NK_CAST)
            outer = NodeLhs(outer);
        return NodeKind(outer) == NK_COMMA ? 0 : address;
    }
    Node *call = plain ? n : NodeLhs(NodeChildAt(n, NodeChildCount(n) - 1));
    while (NodeKind(call) == NK_CAST)
        call = NodeLhs(call);
    if (!plain && !cc_calls(call, "__cccc_check_bounds") &&
        !cc_calls(call, "__cccc_check_copy"))
        return 0;
    Node *pointer = CallArgAt(call, 0);
    while (NodeKind(pointer) == NK_CAST)
        pointer = NodeLhs(pointer);
    return pointer;
}

// The same, only if it can be read a second time.
[[cccc::comptime]] Node *cc_unchecked(Node *address) {
    Node *n = cc_wrapped(address);
    return n && n != address && cc_has_effects(n) ? 0 : n;
}

// What a row or member array is part of: a variable, or with `*through` set the
// pointer it is reached through. NULL for anything else.
[[cccc::comptime]] Node *cc_outer(Node *root, bool *through) {
    int kind = NodeKind(root);
    *through = false;
    if ((kind != NK_MEMBER && kind != NK_DEREF) || !cc_is_array(NodeType(root)))
        return 0;
    Node *at = root;
    for (;;) {
        kind = NodeKind(at);
        if (kind == NK_MEMBER) {
            at = NodeLhs(at);
        } else if (kind == NK_DEREF) {
            Node *base = cc_root(NodeLhs(at));
            if (!cc_is_array(NodeType(base))) {
                Node *pointer = cc_unchecked(NodeLhs(at));
                *through      = pointer != 0;
                return pointer;
            }
            at = base;
        } else {
            return kind == NK_VAR ? at : 0;
        }
    }
}

// The function a call names, as `f`, `*f` or `&f`; NULL if it goes through a
// pointer.
[[cccc::comptime]] Obj *cc_named_callee(Node *call) {
    Node *target = NodeLhs(call);
    while (NodeKind(target) == NK_DEREF || NodeKind(target) == NK_ADDR)
        target = NodeLhs(target);
    if (NodeKind(target) != NK_VAR || !ObjIsFunction(NodeVarObj(target)))
        return 0;
    return NodeVarObj(target);
}

// The functions whose result has a size their arguments give: 1 the first, 2 the
// product of both, 3 the second.
struct CcAllocator {
    const char *name;
    int         args, form;
};

[[cccc::comptime]] const struct CcAllocator *cc_allocator(int i) {
    static const struct CcAllocator known[CC_ALLOCATORS] = {
        {"malloc", 1, 1},
        {"calloc", 2, 2},
        {"realloc", 2, 3},
        {"aligned_alloc", 2, 3},
    };
    return &known[i];
}

// How the arguments of a call to an allocator give the size of what it returns.
// 0 for any other call.
[[cccc::comptime]] int cc_allocates(Node *root) {
    if (NodeKind(root) != NK_FUNCALL || TypeKind(NodeType(root)) != TK_PTR)
        return 0;
    Obj *callee = cc_named_callee(root);
    if (!callee || ObjIsStatic(callee) || FnBody(callee))
        return 0;
    for (int i = 0; i < CC_ALLOCATORS; i++)
        if (CallArgCount(root) == cc_allocator(i)->args &&
            !strcmp(ObjName(callee), cc_allocator(i)->name))
            return cc_allocator(i)->form;
    return 0;
}

// Whether a call through a pointer of type `type` may reach allocator `i`: one
// the program declares and does not define.
[[cccc::comptime]] bool cc_reaches(struct CcFn *f, Type *type, int i) {
    if (TypeParamCount(type) != cc_allocator(i)->args)
        return false;
    if (!f->allocator_known[i]) {
        Obj *fn               = FindGlobal(cc_allocator(i)->name);
        f->allocator_known[i] = true;
        if (fn && ObjIsFunction(fn) && !ObjIsStatic(fn) && !FnBody(fn))
            f->allocator[i] = fn;
    }
    return f->allocator[i] && cc_same_shape(type, ObjType(f->allocator[i]));
}

// Whether `root` calls through a pointer that may be to an allocator.
[[cccc::comptime]] bool cc_may_allocate(struct CcFn *f, Node *root) {
    if (NodeKind(root) != NK_FUNCALL || TypeKind(NodeType(root)) != TK_PTR ||
        cc_named_callee(root))
        return false;
    Type *type = cc_callee(f->fn, root);
    for (int i = 0; i < CC_ALLOCATORS; i++)
        if (cc_reaches(f, type, i))
            return true;
    return false;
}

// The size of what such a call returns, by what `target` turns out to be, or -1
// for a function that is no allocator.
[[cccc::comptime]] Node *cc_reached_size(struct CcFn *f, Type *type,
                                         Node *target, Node **args) {
    Node *size = Quote("-1LL");
    for (int i = CC_ALLOCATORS - 1; i >= 0; i--) {
        if (!cc_reaches(f, type, i))
            continue;
        size = MakeCond(Quote("(void (*)(void))($1) == (void (*)(void))($2)",
                              CopyNode(target),
                              MakeVarRef(cc_allocator(i)->name)),
                        cc_allocated(cc_allocator(i)->form, args), size);
    }
    return size;
}

[[cccc::comptime]] Node *cc_allocated(int form, Node **args) {
    return form == 2 ? Quote("__cccc_libc_mul($1, $2)", CopyNode(args[0]),
                             CopyNode(args[1]))
                     : Quote("(long long)($1)",
                             CopyNode(args[form == 1 ? 0 : 1]));
}

[[cccc::comptime]] struct CcRun *cc_run_of(struct CcFn *f, Node *store) {
    int i = f->nrun ? cc_map_get(&f->bystore, store) : 0;
    return i ? &f->run[i - 1] : 0;
}

// The store into a checked pointer that `value` is, as in `p = s.q = r`. Its
// declared bounds may not hold yet, so only what was stored says anything.
[[cccc::comptime]] Node *cc_chained(struct CcFn *f, Node *value) {
    for (;;) {
        if (cc_run_of(f, value))
            return value;
        int kind = NodeKind(value);
        if (kind == NK_CAST)
            value = NodeLhs(value);
        else if (kind == NK_COMMA)
            value = NodeRhs(value);
        else if (kind == NK_ADD || kind == NK_SUB) {
            int left = TypeKind(NodeType(NodeLhs(value)));
            value    = left == TK_PTR || left == TK_ARRAY || left == TK_VLA
                           ? NodeLhs(value)
                           : NodeRhs(value);
        } else if (kind == NK_ASSIGN && !cc_steps(value)) {
            int lvalue = NodeKind(NodeLhs(value));
            if ((lvalue == NK_VAR || lvalue == NK_MEMBER) &&
                cc_ranged(cc_decl_of(f->fn, NodeLhs(value))))
                return value;
            return 0;
        } else {
            return 0;
        }
    }
}

// Whether `value` points into an unbounded string.
[[cccc::comptime]] bool cc_open_source(struct CcFn *f, Node *value) {
    Node *inner = cc_chained(f, value);
    // A store into a bounded pointer gives that pointer's range.
    if (inner)
        return cc_open_string(cc_decl_of(f->fn, NodeLhs(inner))) &&
               cc_open_source(f, NodeRhs(inner));
    Node         *root = cc_root(value);
    struct CcDecl d    = cc_decl_of(f->fn, root);
    if (cc_ranged(d))
        return cc_open_string(d);
    struct CcCarry *source = cc_carry_of(f, root);
    return source && (source->from & CCR_STRING);
}

// CCR_* of the range `value` comes with.
[[cccc::comptime]] int cc_roots(struct CcFn *f, Node *value, bool *nt) {
    Node *inner = cc_chained(f, value);
    if (inner) {
        struct CcRun *run = cc_run_of(f, inner);
        if (run)
            return CCR_ACCESS;
        return cc_roots(f, NodeRhs(inner), nt) ||
                       (!cc_open_string(cc_decl_of(f->fn, NodeLhs(inner))) &&
                        cc_open_source(f, NodeRhs(inner)))
                   ? CCR_ACCESS
                   : 0;
    }
    Node         *root = cc_root(value);
    struct CcDecl d    = cc_decl_of(f->fn, root);
    if (cc_ranged(d)) {
        *nt = cc_kind(d) == CCK_NTARRAY;
        // Without bounds only the terminator is known to follow the pointer's
        // current value, which a copy taken now would not move with.
        if (*nt && !cc_is_array(d.type) && !cc_param_bound(d) &&
            !cc_has(d, "count") && !cc_has(d, "byte_count") &&
            !cc_has(d, "bounds"))
            return 0;
        return CCR_ACCESS;
    }
    struct CcCarry *source = cc_carry_of(f, root);
    if (source) {
        *nt = source->nt;
        return source->from & ~CCR_STRING;
    }
    if (cc_allocates(root))
        return CCR_EXTENT | CCR_ALLOC;
    if (cc_may_allocate(f, root))
        return CCR_MAYBE | CCR_ALLOC;
    struct CcCarry *rows = cc_row_carry(f, root);
    if (rows) {
        *nt = rows->nt || (rows->from & CCR_NTROWS);
        return CCR_ACCESS;
    }
    Node *object = cc_object(f, root);
    if (!object)
        return 0;
    int kind = NodeKind(object);
    return kind == NK_MEMBER || kind == NK_DEREF ? CCR_EXTENT | CCR_SUB
                                                 : CCR_EXTENT;
}

// Whether some of the ranges in `from` are known to be there as it is compiled.
[[cccc::comptime]] bool cc_certain(int from) {
    return (from & ~(CCR_MAYBE | CCR_ALLOC)) != 0;
}

// Whether `value` has a range for a raw memory function, which may have the
// whole object where only a part of it is named.
[[cccc::comptime]] bool cc_raw_roots(struct CcFn *f, Node *value) {
    bool nt = false, through = false;
    if (cc_roots(f, value, &nt))
        return true;
    Node *outer = cc_outer(cc_root(value), &through);
    return outer && through && cc_roots(f, outer, &nt);
}

// The range of the whole object a row or member is part of.
[[cccc::comptime]] void cc_whole(struct CcFn *f, Node *root, Node **before,
                                 struct CcRange *range) {
    bool  through = false, nt = false;
    Node *outer = cc_outer(root, &through);
    if (!outer)
        return;
    if (!through) {
        if (!cc_sizable(f, outer))
            return;
        range->wlo = Quote("(char *)&($1)", CopyNode(outer));
        range->whi = cc_object_end(f, outer);
    } else if (cc_roots(f, outer, &nt)) {
        Node *end = 0;
        cc_capture(f, outer, before, &range->wlo, &range->whi, &end, true);
    } else {
        range->wlo = Quote("(char *)1");
        range->whi = Quote("(char *)0");
    }
}

// The range of `value`, evaluated after `*before`. `value` may be changed to
// read a temporary that `*before` sets. `raw` asks for the whole object too.
[[cccc::comptime]] void cc_source(struct CcFn *f, Node *value, Node **before,
                                  struct CcRange *range, bool raw) {
    bool nt = false;
    *range  = (struct CcRange){0, 0, 0, 0, 0, 0, 0};
    if (!cc_roots(f, value, &nt) && !(raw && cc_raw_roots(f, value)))
        return;
    Node         *inner = cc_chained(f, value);
    struct CcRun *run   = inner ? cc_run_of(f, inner) : 0;
    cc_lift_commas(before, value);
    Node           *root   = cc_root(value);
    struct CcDecl   d      = cc_decl_of(f->fn, root);
    struct CcCarry *source = cc_ranged(d) ? 0 : cc_carry_of(f, root);
    struct CcCarry *rows   = cc_ranged(d) ? 0 : cc_row_carry(f, root);
    if (run && run->lo) {
        range->lo  = CopyNode(run->lo);
        range->hi  = CopyNode(run->hi);
        range->end = CopyNode(run->end);
    } else if (source) {
        if (source->from & CCR_ACCESS) {
            range->lo  = CopyNode(source->lo);
            range->hi  = CopyNode(source->hi);
            range->end = CopyNode(source->end);
        }
        if (source->from & (CCR_EXTENT | CCR_MAYBE)) {
            range->alo = CopyNode(source->alo);
            range->ahi = CopyNode(source->ahi);
        }
        if (raw && source->wlo) {
            range->wlo = CopyNode(source->wlo);
            range->whi = CopyNode(source->whi);
        }
    } else if (cc_ranged(d)) {
        bool  through = false;
        // Data written over an ntarray may not reach its terminator.
        Node *outer   = raw && !(nt && f->narrow) ? cc_outer(root, &through) : 0;
        if (outer && (through ? cc_roots(f, outer, &nt)
                              : cc_sizable(f, outer))) {
            cc_whole(f, root, before, range);
            return;
        }
        Node *lo = 0, *hi = 0, *wide = 0;
        cc_bounds(f, value, d, true, before, &lo, &hi, &wide);
        // `bounds(lo, hi)` the wrong way round is empty, not unchecked.
        range->end = Quote("__cccc_copy_hi((const void *)($1), "
                           "(const void *)($2), 0)",
                           CopyNode(lo), wide);
        range->hi  = Quote("__cccc_copy_hi((const void *)($1), "
                           "(const void *)($2), 0)",
                           CopyNode(lo), hi);
        range->lo  = lo;
    } else if (rows) {
        cc_carried_row(root, rows, before, &range->lo, &range->hi, &range->end);
    } else if (cc_allocates(root) || cc_may_allocate(f, root)) {
        int   form   = cc_allocates(root);
        Type *type   = cc_callee(f->fn, root);
        Node *target = NodeLhs(root), *through = 0;
        Node *args[2];
        if (!form) {
            through = MakeLocalVarUnique(MakePointer(type));
            *before = cc_then(*before, MakeAssign(through, cc_move(target)));
            ReplaceNode(target, CopyNode(through));
        }
        for (int i = 0; i < CallArgCount(root); i++)
            args[i] = cc_hoist(before, CallArgAt(root, i));
        Node *got  = cc_hoist(before, root);
        Node *size = form ? cc_allocated(form, args)
                          : cc_reached_size(f, type, through, args);
        range->alo = Quote("(char *)($1)", CopyNode(got));
        range->ahi = Quote("(char *)__cccc_copy_end((const void *)($1), "
                           "(long long)($2), 1)",
                           CopyNode(got), size);
    } else {
        if (raw)
            cc_whole(f, root, before, range);
        Node *object = cc_object(f, root);
        if (!object)
            return;
        cc_once(before, object); // in place, so `object` stays the object
        range->alo = Quote("(char *)&($1)", CopyNode(object));
        range->ahi = cc_object_end(f, object);
        // A row, or a member of an element, outside its array has no range.
        for (Node *at = object;;) {
            int kind = NodeKind(at);
            if (kind == NK_MEMBER) {
                at = NodeLhs(at);
                continue;
            }
            if (kind != NK_DEREF)
                break;
            Node *array = cc_root(NodeLhs(at));
            // Nor is one clipped to an array that may be longer than declared.
            if (!cc_is_array(NodeType(array)) || !cc_object(f, array))
                break;
            range->ahi = Quote("(char *)__cccc_row_clip((const void *)($1), "
                               "(const void *)($2), (const void *)&($3), "
                               "(const void *)($4))",
                               CopyNode(range->alo), range->ahi,
                               CopyNode(array), cc_object_end(f, array));
            at = array;
        }
    }
}

[[cccc::comptime]] void cc_string_source(struct CcFn *f, Node *value,
                                         Node **base, Node **elem);

// Readies the unbounded string `value` may point into, to be read as the source
// of a comparison. What names it is read before `value` is evaluated.
[[cccc::comptime]] bool cc_string(struct CcFn *f, Node *value, Node **before,
                                  struct CcString *string) {
    if (!cc_open_source(f, value))
        return false;
    struct CcSeen *seen = cc_seen_of(f, cc_root(value));
    cc_lift_commas(before, value);
    Node *base = 0, *elem = 0;
    cc_string_source(f, value, &base, &elem);
    string->scan  = cc_scan_of(f, seen);
    string->start = 0;
    if (base) {
        string->start = MakeLocalVarUnique(MakePointer(GetType("char")));
        *before       = cc_then(*before, MakeAssign(string->start, base));
    }
    string->size = MakeLocalVarUnique(GetType("long"));
    *before      = cc_then(*before, MakeAssign(string->size, elem));
    return true;
}

// Fills in the range of `string`, whose value is `held`, as far as `need`.
[[cccc::comptime]] Node *cc_string_range(struct CcString *string, Node *held,
                                         Node *need, bool ends) {
    return Quote("__cccc_string_range((const char *)($1), $2, "
                 "(const char *)($3), $4, (const char **)&$5, "
                 "(const char **)&$6, (const char **)&$7, $8)",
                 CopyNode(string->start ? string->start : held),
                 CopyNode(string->size), need, CopyNode(string->scan),
                 CopyNode(string->lo),
                 CopyNode(string->hi), CopyNode(string->end),
                 MakeIntLiteral(ends));
}

// Puts a range into three temporaries for a check: the carried one, or the
// object's where that is none.
[[cccc::comptime]] void cc_capture_range(struct CcRange *range, Node **before,
                                         Node **lo, Node **hi, Node **end) {
    struct CcRange r = *range;
    Type *type = MakePointer(GetType("char"));
    *lo        = MakeLocalVarUnique(type);
    *hi        = MakeLocalVarUnique(type);
    *end       = MakeLocalVarUnique(type);
    Node *set;
    if (!r.lo && !r.alo) { // none, until a string's is filled in
        set = Quote("($1 = (char *)1, $2 = 0, $3 = 0)", CopyNode(*lo),
                    CopyNode(*hi), CopyNode(*end));
    } else if (r.lo && r.alo) {
        set = Quote("((char *)($1) <= (char *)($2) "
                    "? ($3 = (char *)($1), $4 = (char *)($2), "
                    "$5 = (char *)($6)) "
                    ": ($3 = $7, $4 = $8, $5 = $4))",
                    r.lo, r.hi, CopyNode(*lo), CopyNode(*hi), CopyNode(*end),
                    r.end, r.alo, r.ahi);
    } else if (r.lo) {
        set = Quote("($1 = (char *)($2), $3 = (char *)($4), "
                    "$5 = (char *)($6))",
                    CopyNode(*lo), r.lo, CopyNode(*hi), r.hi, CopyNode(*end),
                    r.end);
    } else {
        set = Quote("($1 = $2, $3 = $4, $5 = $3)", CopyNode(*lo), r.alo,
                    CopyNode(*hi), r.ahi, CopyNode(*end));
    }
    *before = cc_then(*before, set);
}

// The range of `value` for a check; `raw` takes the whole object it is part of.
[[cccc::comptime]] void cc_capture(struct CcFn *f, Node *value, Node **before,
                                   Node **lo, Node **hi, Node **end, bool raw) {
    struct CcRange  r    = {0, 0, 0, 0, 0, 0, 0};
    struct CcCarry *rows = raw ? cc_row_carry(f, cc_root(value)) : 0;
    // Data written over an ntarray's row may not reach its terminator.
    if (rows && !(f->narrow && (rows->from & CCR_NTROWS))) {
        r.lo  = CopyNode(rows->lo);
        r.hi  = CopyNode(rows->hi);
        r.end = CopyNode(rows->end);
        r.alo = rows->alo ? CopyNode(rows->alo) : 0;
        r.ahi = rows->ahi ? CopyNode(rows->ahi) : 0;
    } else {
        cc_source(f, value, before, &r, raw);
    }
    if (r.wlo) {
        r.alo = r.wlo;
        r.ahi = r.whi;
    }
    cc_capture_range(&r, before, lo, hi, end);
}

// The check that what `d` declares for `value` lies inside [slo, shi).
[[cccc::comptime]] Node *cc_covers(struct CcDecl d, struct CcScope *scope,
                                   Node *value, Node *slo, Node *shi,
                                   Node *send, bool required,
                                   struct CcString *string) {
    Node *lo = 0, *hi = 0;
    cc_range(d, value, scope, false, &lo, &hi);
    Type *own = scope->args || !d.sized ? d.type : d.sized;
    Node *nt  = cc_kind(d) == CCK_NTARRAY ? cc_sizeof(TypeBase(own), scope)
                                          : MakeIntLiteral(0);
    Node *end = Quote("__cccc_copy_hi((const void *)($1), "
                      "(const void *)($2), $3)",
                      CopyNode(lo), CopyNode(hi), nt);
    hi        = Quote("__cccc_copy_hi((const void *)($1), "
                      "(const void *)($2), 0)",
                      CopyNode(lo), hi);
    Node *scan = 0;
    if (string) // a `const` target may take the null
        scan = Quote("(($1) && ($2)) ? $3 : (void)0", CopyNode(value),
                     CopyNode(string->size),
                     cc_string_range(string, value, CopyNode(end),
                                     TypeIsConst(TypeBase(d.type))));
    // The bounds are read only when there is something to compare them with.
    Node *wanted =
        Quote("__cccc_check_wanted((const void *)($1), (const void *)($2), "
              "(const void *)($3), $4)",
              CopyNode(slo), CopyNode(shi), CopyNode(value),
              MakeIntLiteral(required));
    // The terminator is part of the array a pointer to arrays points at.
    if (TypeKind(d.type) == TK_PTR && cc_is_array(TypeBase(d.type)))
        shi = send;
    Node *check =
        Quote("__cccc_check_range((const void *)($1), (const void *)($2), "
              "(const void *)($3), (const void *)($4), "
              "(const void *)($5), (const void *)($6))",
              CopyNode(slo), CopyNode(shi), CopyNode(send), lo, hi, end);
    check = MakeCond(wanted, check, Quote("(void)0"));
    return scan ? MakeComma(scan, check) : check;
}

#endif // __CCCC_CHECKED_RANGES_H
