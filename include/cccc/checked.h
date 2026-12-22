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

// ---- Bounds casts ----------------------------------------------------------

// Macros, so that one cast can be given another's result. Only the call's
// arguments are evaluated: the pointer's other uses are in unevaluated places.
#define __cccc_cast(p, call) ((__typeof__(0 ? (p) : (p)))(call))
#define __cccc_elements(p, n)                                                  \
    ((long long)(n) *                                                          \
     (long long)(0 * sizeof(struct {                                           \
                     _Static_assert(                                           \
                         !__builtin_types_compatible_p(                        \
                             __typeof__(0 ? (p) : (p)), void *),               \
                         "a void pointer has no element size; use the "        \
                         "_byte_count cast");                                  \
                     char c;                                                   \
                 }) +                                                          \
                 sizeof *(p)))

#define assume_byte_count(p, n)                                                \
    __cccc_cast(p, __cccc_assume_bytes((const void *)(p), (long long)(n)))
#define assume_count(p, n) assume_byte_count(p, __cccc_elements(p, n))
#define assume_bounds(p, lo, hi)                                               \
    __cccc_cast(p, __cccc_assume_range((const void *)(p), (const void *)(lo),  \
                                       (const void *)(hi)))
#define dynamic_byte_count(p, n)                                               \
    __cccc_cast(p, __cccc_dyn_bytes((const void *)(p), (long long)(n)))
#define dynamic_count(p, n) dynamic_byte_count(p, __cccc_elements(p, n))
#define dynamic_bounds(p, lo, hi)                                              \
    __cccc_cast(p, __cccc_dyn_range((const void *)(p), (const void *)(lo),     \
                                    (const void *)(hi)))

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

// Whether there is anything to compare: a null pointer claims nothing, and
// `slo > shi` is a source of unknown range, which `required` refuses.
[[gnu::weak]]
int __cccc_check_wanted(const void *slo, const void *shi, const void *value,
                        int required) {
    if (!value)
        return 0;
    if ((const char *)slo <= (const char *)shi)
        return 1;
    if (required)
        __cccc_bounds_fail("Checked-pointer source has no bounds", value, 0,
                           value, value);
    return 0;
}

// The range [tlo, thi), readable to `tend`, lies inside the source's.
[[gnu::weak]]
void __cccc_check_range(const void *slo, const void *shi, const void *send,
                        const void *tlo, const void *thi, const void *tend) {
    if ((const char *)tend <= (const char *)tlo)
        return;
    if ((const char *)tlo < (const char *)slo ||
        (const char *)thi > (const char *)shi ||
        (const char *)tend > (const char *)send)
        __cccc_bounds_fail("Checked-pointer bounds exceed the source's", tlo,
                           (const char *)tend - (const char *)tlo, slo, send);
}

[[gnu::weak]]
void __cccc_dynamic_fail(void) {
    dprintf(2, "\n========== CHECKED DYNAMIC_CHECK FAILED ==========\n");
    __cccc_bounds_stop();
}

// The bounds casts: the attributes on the result are the range claimed. The
// pass checks a `dyn` one against the range of what it is given.
[[gnu::weak]]
void * @array @byte_count(n) __cccc_assume_bytes(const void *p, long long n) {
    return (void *)p;
}

[[gnu::weak]]
void * @array @bounds(lo, hi)
__cccc_assume_range(const void *p, const void *lo, const void *hi) {
    return (void *)p;
}

[[gnu::weak]]
void * @array @byte_count(n) __cccc_dyn_bytes(const void *p, long long n) {
    return (void *)p;
}

[[gnu::weak]]
void * @array @bounds(lo, hi)
__cccc_dyn_range(const void *p, const void *lo, const void *hi) {
    return (void *)p;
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

// What a value's range can come from.
#define CCR_ACCESS 1 // a checked pointer: accesses are checked
#define CCR_EXTENT 2 // an object of known size: checked when it moves on

// A plain local that takes its range from what is assigned to it, held in
// locals of its own. Accesses stop at `hi`, and a read may go on to `end`, past
// an ntarray's terminator. [alo, ahi) is the object it last pointed into.
struct CcCarry {
    Obj  *var;
    Node *lo, *hi, *end, *alo, *ahi;
    bool  out;  // cannot be followed
    int   from; // CCR_* of the ranges it is given
    bool  nt;   // one may end at a terminator
};

// The range of one value: the carried one, the object's, or both.
struct CcRange {
    Node *lo, *hi, *end, *alo, *ahi;
};

// A pointer stored into a checked variable or member. Its check runs after
// `anchor`, the last of the writes to the names its bounds use.
// TODO(#396): eight names a bounds expression; writes to more do not join.
struct CcRun {
    Node       *store, *anchor, *check;
    Node       *lo, *hi, *end; // the range of what was stored
    bool        open;
    Obj        *vars[8];
    const char *members[8];
    int         nvars, nmembers;
};

struct CcFn {
    Obj            *fn;
    struct CcCarry *carry;
    int             ncarry;
    bool            checks;
    struct CcRun   *run;
    int             nrun;
    Node          **saved;     // parameters as at entry, for return bounds
    // The conditions already given a local, and those locals, which FnLocalAt
    // does not list.
    Node          **joined;
    Obj           **held;
    int             njoined;
    Obj            *alias;     // the temporary an update writes through,
    Node           *alias_of;  // and what it points at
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

// The library's helpers need no validating, and doing it faults under -3.
// TODO(#400): a program with attributes of its own still faults there.
[[cccc::comptime]] bool cc_own(AttrTarget *target) {
    return !strncmp(AttrTargetName(target), "__cccc_", 7);
}

[[cccc::comptime]] void cc_check_kind(AttrTarget *target) {
    if (cc_own(target))
        return;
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
    if (cc_own(target))
        return;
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

[[cccc::comptime]] inline Node *dynamic_check(Node *condition) {
    if (cc_has_effects(condition))
        MacroErrorAt(condition, "a dynamic_check condition cannot have side "
                                "effects");
    const char *option = PluginOption("checked");
    if (option && !strcmp(option, "off"))
        return Quote("((void)0)");
    return Quote("(($1) ? (void)0 : __cccc_dynamic_fail())", condition);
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
    int kind = d.type ? cc_kind(d) : CCK_NONE;
    return kind && (kind != CCK_ARRAY || cc_has(d, "count") ||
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

// The range `d` declares for the pointer `self`. A `copy` of a pointer does not
// trap on a count that is not a range.
[[cccc::comptime]] void cc_range(struct CcDecl d, Node *self,
                                 struct CcScope *scope, bool copy, Node **lo,
                                 Node **hi) {
    Node *base = MakeCast(CopyNode(self), d.type);
    if (cc_has(d, "bounds")) {
        *lo = cc_bind(cc_arg(d, "bounds", 0), scope);
        *hi = cc_bind(cc_arg(d, "bounds", 1), scope);
        return;
    }
    Node *count = 0;
    Node *elem  = MakeIntLiteral(1);
    if (cc_has(d, "count")) {
        count = cc_bind(cc_arg(d, "count", 0), scope);
        elem  = MakeIntLiteral(TypeSize(TypeBase(d.type)));
    } else if (cc_has(d, "byte_count")) {
        count = cc_bind(cc_arg(d, "byte_count", 0), scope);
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

    cc_range(d, self, &scope, copy, lo, hi);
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
    if (carry && !(carry->from & CCR_ACCESS))
        carry = 0;
    if (!cc_ranged(d) && !carry)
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
    return carry && (carry->from & CCR_ACCESS) && carry->nt;
}

// `p[i] = v` through an ntarray: only a null may land on the terminator.
[[cccc::comptime]] void cc_store(struct CcFn *f, Node *assign) {
    Node           *deref   = NodeLhs(assign);
    Node           *address = NodeLhs(deref);
    Node           *root    = cc_root(address);
    struct CcDecl   d       = cc_decl_of(f->fn, root);
    struct CcCarry *carry   = cc_ranged(d) ? 0 : cc_carry_of(f, root);
    if (carry && !(carry->from & CCR_ACCESS))
        carry = 0;
    Node *before = 0, *lo = 0, *hi = 0, *end = 0;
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
    return kind != TK_ARRAY;
}

// A struct whose last member is a flexible array.
[[cccc::comptime]] bool cc_flexible(Type *type) {
    if (TypeKind(type) != TK_STRUCT || !StructMemberCount(type))
        return false;
    Type *last = MemberType(StructMemberAt(type, StructMemberCount(type) - 1));
    return TypeKind(last) == TK_ARRAY && TypeArrayLen(last) <= 0;
}

[[cccc::comptime]] bool cc_is_local(Obj *fn, Obj *var) {
    int i;
    for (; fn; fn = FnParent(fn))
        for (int j = 0; j < FnLocalCount(fn); j++)
            if (FnLocalAt(fn, j) == var)
                return true;
    return false;
}

// The object of known size `root` is the address of, or NULL.
[[cccc::comptime]] Node *cc_object(struct CcFn *f, Node *root) {
    int kind = NodeKind(root);
    if (kind == NK_ADDR) {
        Node *var = NodeLhs(root);
        if (NodeKind(var) != NK_VAR)
            return 0;
        Obj  *obj  = NodeVarObj(var);
        Type *type = NodeType(var);
        if (ObjIsFunction(obj) || TypeSize(type) <= 0 || cc_flexible(type) ||
            TypeKind(type) == TK_VLA ||
            !(ObjIsDefinition(obj) || cc_is_local(f->fn, obj)))
            return 0;
        return var;
    }
    Type *type = NodeType(root);
    if (TypeKind(type) != TK_ARRAY || TypeSize(type) <= 0)
        return 0;
    if (kind == NK_VAR)
        return root;
    if (kind == NK_MEMBER)
        return cc_stretches(root) ? 0 : root;
    if (kind == NK_DEREF) // a row
        return cc_object(f, cc_root(NodeLhs(root))) ? root : 0;
    return 0;
}

[[cccc::comptime]] struct CcRun *cc_run_of(struct CcFn *f, Node *store) {
    for (int i = 0; i < f->nrun; i++)
        if (f->run[i].store == store)
            return &f->run[i];
    return 0;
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
            value    = left == TK_PTR || left == TK_ARRAY ? NodeLhs(value)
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

// CCR_* of the range `value` comes with.
[[cccc::comptime]] int cc_roots(struct CcFn *f, Node *value, bool *nt) {
    Node *inner = cc_chained(f, value);
    if (inner) {
        struct CcRun *run = cc_run_of(f, inner);
        if (run)
            return CCR_ACCESS;
        return cc_roots(f, NodeRhs(inner), nt) ? CCR_ACCESS : 0;
    }
    Node         *root = cc_root(value);
    struct CcDecl d    = cc_decl_of(f->fn, root);
    if (cc_ranged(d)) {
        *nt = cc_kind(d) == CCK_NTARRAY;
        // Without bounds only the terminator is known to follow the pointer's
        // current value, which a copy taken now would not move with.
        if (*nt && !cc_has(d, "count") && !cc_has(d, "byte_count") &&
            !cc_has(d, "bounds"))
            return 0;
        return CCR_ACCESS;
    }
    struct CcCarry *source = cc_carry_of(f, root);
    if (source) {
        *nt = source->nt;
        return source->from;
    }
    return cc_object(f, root) ? CCR_EXTENT : 0;
}

// The range of `value`, evaluated after `*before`. `value` may be changed to
// read a temporary that `*before` sets.
[[cccc::comptime]] void cc_source(struct CcFn *f, Node *value, Node **before,
                                  struct CcRange *range) {
    bool nt = false;
    *range  = (struct CcRange){0, 0, 0, 0, 0};
    if (!cc_roots(f, value, &nt))
        return;
    Node         *inner = cc_chained(f, value);
    struct CcRun *run   = inner ? cc_run_of(f, inner) : 0;
    cc_lift_commas(before, value);
    Node           *root   = cc_root(value);
    struct CcDecl   d      = cc_decl_of(f->fn, root);
    struct CcCarry *source = cc_ranged(d) ? 0 : cc_carry_of(f, root);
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
        if (source->from & CCR_EXTENT) {
            range->alo = CopyNode(source->alo);
            range->ahi = CopyNode(source->ahi);
        }
    } else if (cc_ranged(d)) {
        Node *lo = 0, *hi = 0;
        cc_bounds(f->fn, value, d, true, before, &lo, &hi);
        // `bounds(lo, hi)` the wrong way round is empty, not unchecked.
        range->end = Quote("__cccc_copy_hi((const void *)($1), "
                           "(const void *)($2), $3)",
                           CopyNode(lo), CopyNode(hi),
                           MakeIntLiteral(nt ? TypeSize(TypeBase(d.type)) : 0));
        range->hi  = Quote("__cccc_copy_hi((const void *)($1), "
                           "(const void *)($2), 0)",
                           CopyNode(lo), hi);
        range->lo  = lo;
    } else {
        Node *object = cc_object(f, root);
        cc_once(before, object); // in place, so `object` stays the object
        range->alo = Quote("(char *)&($1)", CopyNode(object));
        range->ahi = Quote("(char *)&($1) + $2", CopyNode(object),
                           MakeIntLiteral(TypeSize(NodeType(object))));
    }
}

// Puts the range of `value` into three temporaries for a check: the carried
// one, or the object's where that is none.
[[cccc::comptime]] void cc_capture(struct CcFn *f, Node *value, Node **before,
                                   Node **lo, Node **hi, Node **end) {
    struct CcRange r;
    cc_source(f, value, before, &r);
    Type *type = MakePointer(GetType("char"));
    *lo        = MakeLocalVarUnique(type);
    *hi        = MakeLocalVarUnique(type);
    *end       = MakeLocalVarUnique(type);
    Node *set;
    if (r.lo && r.alo) {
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

// The check that what `d` declares for `value` lies inside [slo, shi).
[[cccc::comptime]] Node *cc_covers(struct CcDecl d, struct CcScope *scope,
                                   Node *value, Node *slo, Node *shi,
                                   Node *send, bool required) {
    Node *lo = 0, *hi = 0;
    cc_range(d, value, scope, false, &lo, &hi);
    Node *nt  = MakeIntLiteral(
        cc_kind(d) == CCK_NTARRAY ? TypeSize(TypeBase(d.type)) : 0);
    Node *end = Quote("__cccc_copy_hi((const void *)($1), "
                      "(const void *)($2), $3)",
                      CopyNode(lo), CopyNode(hi), nt);
    hi        = Quote("__cccc_copy_hi((const void *)($1), "
                      "(const void *)($2), 0)",
                      CopyNode(lo), hi);
    // The bounds are read only when there is something to compare them with.
    Node *wanted =
        Quote("__cccc_check_wanted((const void *)($1), (const void *)($2), "
              "(const void *)($3), $4)",
              CopyNode(slo), CopyNode(shi), CopyNode(value),
              MakeIntLiteral(required));
    Node *check =
        Quote("__cccc_check_range((const void *)($1), (const void *)($2), "
              "(const void *)($3), (const void *)($4), "
              "(const void *)($5), (const void *)($6))",
              CopyNode(slo), CopyNode(shi), CopyNode(send), lo, hi, end);
    return MakeCond(wanted, check, Quote("(void)0"));
}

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
    int count = NodeChildCount(n);
    for (int i = 0; i < count; i++)
        cc_scan_escapes(f, NodeChildAt(n, i), in_asm || kind == NK_ASM);
}

// One round of following ranges from local to local.
[[cccc::comptime]] bool cc_scan_roots(struct CcFn *f, Node *n) {
    bool            changed = false, nt = false;
    struct CcCarry *carry   = cc_assigns(f, n);
    int             from    = carry ? cc_roots(f, NodeRhs(n), &nt) : 0;
    if (from) {
        changed     = (from & ~carry->from) || (nt && !carry->nt);
        carry->from |= from;
        carry->nt   = carry->nt || nt;
    }
    int count = NodeChildCount(n);
    for (int i = 0; i < count; i++)
        if (cc_scan_roots(f, NodeChildAt(n, i)))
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
}

// Which locals and plain parameters take a range, and from what.
[[cccc::comptime]] void cc_find_carries(struct CcFn *f) {
    f->ncarry = 0;
    for (int i = 0; i < FnLocalCount(f->fn); i++) {
        Obj *var = FnLocalAt(f->fn, i);
        cc_may_carry(f, var, (struct CcDecl){ObjType(var), 0});
    }
    // A parameter's attributes are on the function type.
    for (int i = 0; i < FnParamCount(f->fn); i++)
        cc_may_carry(f, FnParamAt(f->fn, i),
                     (struct CcDecl){TypeParamAt(ObjType(f->fn), i), 0});
    for (int i = 0; i < f->njoined; i++)
        f->carry[f->ncarry++] = (struct CcCarry){f->held[i]};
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
        if (carry->from & CCR_EXTENT) {
            carry->alo = MakeLocalVarUnique(range);
            carry->ahi = MakeLocalVarUnique(range);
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
    int count = NodeChildCount(n);
    for (int i = 0; i < count; i++)
        total += cc_count_choices(NodeChildAt(n, i));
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
    return cc_roots(f, value, &nt) != 0;
}

[[cccc::comptime]] bool cc_join_choice(struct CcFn *f, Node *n, Node *into) {
    for (int i = 0; i < f->njoined; i++)
        if (f->joined[i] == n)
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
    f->joined[f->njoined++]  = chosen;
    ReplaceNode(n, MakeComma(chosen, held));
    return true;
}

// `into` is the checked pointer that `n` is being assigned to, if any.
[[cccc::comptime]] bool cc_join(struct CcFn *f, Node *n, Node *into) {
    int  kind    = NodeKind(n);
    bool changed = false;
    int  count   = NodeChildCount(n);
    for (int i = 0; i < count; i++) {
        Node *child = NodeChildAt(n, i);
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

// Puts `step` ahead of the function's body.
[[cccc::comptime]] void cc_prepend(struct CcFn *f, Node *step) {
    Node *body = FnBody(f->fn);
    NodeSetNext(step, NodeBody(body));
    NodeSetBody(body, step);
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
    }
}

// `q = v` also stores the ranges `v` comes with. All are worked out before any
// is stored, since `v` may be read through `q`.
[[cccc::comptime]] void cc_assign_carry(struct CcFn *f, Node *assign,
                                        struct CcCarry *carry) {
    Node          *value  = NodeRhs(assign);
    Node          *before = 0;
    struct CcRange r;
    cc_source(f, value, &before, &r);
    Node *from[5] = {r.lo, r.hi, r.end, r.alo, r.ahi};
    Node *into[5] = {carry->lo, carry->hi, carry->end, carry->alo, carry->ahi};
    Type *type    = MakePointer(GetType("char"));
    Node *stores  = 0;
    for (int i = 0; i < 5; i++) {
        if (!into[i])
            continue;
        Node *next = MakeLocalVarUnique(type);
        // No range is `lo` above `hi`.
        Node *got = from[i]
                        ? Quote("(char *)($1)", from[i])
                        : Quote(i == 0 || i == 3 ? "(char *)1" : "(char *)0");
        before = cc_then(before, MakeAssign(next, got));
        stores = cc_then(stores, MakeAssign(CopyNode(into[i]), CopyNode(next)));
    }
    Node *held = MakeLocalVarUnique(TypeUnqualified(NodeType(value)));
    Node *next = cc_then(before, MakeAssign(held, cc_move(value)));
    next       = MakeComma(next, MakeComma(stores, CopyNode(held)));
    NodeSetRhs(assign, MakeCast(next, NodeType(value)));
}

// ---- Stores ----------------------------------------------------------------

// The checked declaration a write to `lvalue` must satisfy.
[[cccc::comptime]] struct CcDecl cc_stored(struct CcFn *f, Node *lvalue) {
    struct CcDecl d    = {0, 0};
    int           kind = NodeKind(lvalue);
    if (kind == NK_VAR || kind == NK_MEMBER)
        d = cc_decl_of(f->fn, lvalue);
    if (!cc_ranged(d))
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
    struct CcDecl d   = cc_stored(f, NodeLhs(store));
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

[[cccc::comptime]] Node *cc_uncast(Node *n) {
    while (NodeKind(n) == NK_CAST)
        n = NodeLhs(n);
    return n;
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

// Whether the run's check reads `lvalue`, as `store` would be rewritten by it.
[[cccc::comptime]] bool cc_names_write(struct CcRun *run, Node *lvalue,
                                       Node *object) {
    if (NodeKind(lvalue) == NK_VAR) {
        for (int i = 0; i < run->nvars; i++)
            if (run->vars[i] == NodeVarObj(lvalue))
                return true;
        return false;
    }
    Node *stored = NodeLhs(run->store);
    if (NodeKind(lvalue) != NK_MEMBER || NodeKind(stored) != NK_MEMBER ||
        !cc_same(object, NodeLhs(stored)))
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
    if (NodeKind(x) != NK_MEMBER || NodeKind(y) != NK_MEMBER ||
        !cc_same(NodeLhs(x), NodeLhs(y)))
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
        else if (NodeKind(stored) == NK_MEMBER &&
                 cc_mentions(NodeLhs(stored), lvalue))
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
    } else {
        Obj *owner = cc_param_owner(f->fn, NodeVarObj(lvalue), &position);
        if (owner)
            scope.fn = owner;
    }
    cc_capture(f, value, &before, &lo, &hi, &end);
    run->lo    = lo;
    run->hi    = hi;
    run->end   = end;
    Node *held = MakeLocalVarUnique(TypeUnqualified(NodeType(value)));
    before     = cc_then(before, MakeAssign(held, cc_move(value)));
    NodeSetRhs(assign, MakeCast(MakeComma(before, CopyNode(held)),
                                NodeType(value)));
    run->check = cc_covers(cc_stored(f, lvalue), &scope, held, lo, hi, end,
                           false);
    Node *next = 0;
    if (run->anchor == assign) {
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

// ---- Calls and returns -----------------------------------------------------

[[cccc::comptime]] Type *cc_callee(Node *call) {
    Type *callee = NodeType(NodeLhs(call));
    return TypeKind(callee) == TK_PTR ? TypeBase(callee) : callee;
}

// A call to one of the `dynamic_` casts.
[[cccc::comptime]] bool cc_is_dynamic(Node *call) {
    Node *callee = NodeLhs(call);
    return NodeKind(callee) == NK_VAR &&
           !strncmp(ObjName(NodeVarObj(callee)), "__cccc_dyn_", 11);
}

// The type of a temporary holding `value` as an argument.
[[cccc::comptime]] Type *cc_value_type(Node *value) {
    Type *type = NodeType(value);
    if (TypeKind(type) == TK_ARRAY)
        return MakePointer(TypeBase(type));
    if (TypeKind(type) == TK_FUNC)
        return MakePointer(type);
    return TypeUnqualified(type);
}

// The declared bounds of parameter `i`, if the argument's range can be known.
[[cccc::comptime]] struct CcDecl cc_parameter(struct CcFn *f, Node *call,
                                              int i) {
    Type         *callee = cc_callee(call);
    struct CcDecl d      = {0, 0};
    bool          nt     = false;
    if (i < TypeParamCount(callee))
        d.type = TypeParamAt(callee, i);
    if (!cc_ranged(d) || !cc_roots(f, CallArgAt(call, i), &nt))
        d.type = 0;
    return d;
}

// Arguments go into temporaries, left to right, each with its range; then the
// checks; then the call.
[[cccc::comptime]] void cc_check_call(struct CcFn *f, Node *call) {
    int  n       = CallArgCount(call);
    bool dynamic = cc_is_dynamic(call), nt = false, checked = dynamic;
    if (dynamic && !cc_roots(f, CallArgAt(call, 0), &nt))
        MacroErrorAt(call, "the pointer given to a dynamic_ cast has no known "
                           "bounds; use assume_");
    for (int i = 0; i < n; i++)
        if (cc_parameter(f, call, i).type)
            checked = true;
    if (!checked || !f->checks)
        return;
    if (n > 127)
        MacroErrorAt(call, "too many arguments for parameter bounds");
    Node *args[127], *lo[127], *hi[127], *end[127];
    Node *before = 0, *checks = 0;
    for (int i = 0; i < n; i++) {
        Node *arg = CallArgAt(call, i);
        lo[i]     = 0;
        if (cc_parameter(f, call, i).type || (dynamic && !i))
            cc_capture(f, arg, &before, &lo[i], &hi[i], &end[i]);
        arg     = CallArgAt(call, i);
        args[i] = MakeLocalVarUnique(cc_value_type(arg));
        before  = cc_then(before, MakeAssign(args[i], cc_move(arg)));
        CallSetArg(call, i, CopyNode(args[i]));
    }
    struct CcScope scope = {f->fn, 0, args};
    for (int i = 0; i < n; i++) {
        struct CcDecl d     = {0, 0};
        Node         *value = args[i];
        if (i < TypeParamCount(cc_callee(call)))
            d.type = TypeParamAt(cc_callee(call), i);
        // A dynamic_ cast claims the bounds of its result.
        if (dynamic && !i)
            d.type = TypeReturnType(cc_callee(call));
        if (lo[i] && cc_ranged(d))
            checks = cc_then(checks,
                             cc_covers(d, &scope, value, lo[i], hi[i], end[i],
                                       dynamic && !i));
    }
    Node *next = cc_move(call);
    if (checks)
        next = MakeComma(checks, next);
    ReplaceNode(call, MakeComma(before, next));
}

// Whether `n` names only parameters that a function of `params` has.
[[cccc::comptime]] bool cc_params_exist(Node *n, int params) {
    if (NodeParamIndex(n) >= params)
        return false;
    int count = NodeChildCount(n);
    for (int i = 0; i < count; i++)
        if (!cc_params_exist(NodeChildAt(n, i), params))
            return false;
    return true;
}

[[cccc::comptime]] struct CcDecl cc_returns(struct CcFn *f) {
    struct CcDecl d = {TypeReturnType(ObjType(f->fn)), 0};
    if (!cc_ranged(d))
        d.type = 0;
    // The REPL's wrapper returns whatever type was typed, another function's
    // return bounds and all.
    const char *names[3] = {"count", "byte_count", "bounds"};
    for (int i = 0; d.type && i < 3; i++)
        if (cc_has(d, names[i]) &&
            (!cc_params_exist(cc_arg(d, names[i], 0), FnParamCount(f->fn)) ||
             (i == 2 && !cc_params_exist(cc_arg(d, names[i], 1),
                                         FnParamCount(f->fn)))))
            d.type = 0;
    return d;
}

[[cccc::comptime]] void cc_check_return(struct CcFn *f, Node *ret) {
    struct CcDecl d     = cc_returns(f);
    Node         *value = NodeLhs(ret);
    bool          nt    = false;
    if (!d.type || !value || !cc_roots(f, value, &nt))
        return;
    Node *before = 0, *lo = 0, *hi = 0, *end = 0;
    cc_capture(f, value, &before, &lo, &hi, &end);
    value      = NodeLhs(ret);
    Node *held = MakeLocalVarUnique(TypeUnqualified(NodeType(value)));
    before     = cc_then(before, MakeAssign(held, cc_move(value)));
    struct CcScope scope = {f->fn, 0, f->saved};
    Node *check = cc_covers(d, &scope, held, lo, hi, end, false);
    NodeSetLhs(ret, MakeCast(MakeComma(MakeComma(before, check),
                                       CopyNode(held)),
                             NodeType(value)));
}

// Return bounds are about the arguments the function was called with.
[[cccc::comptime]] void cc_save_params(struct CcFn *f, Node *n) {
    int param = NodeParamIndex(n);
    if (param >= 0 && !f->saved[param]) {
        Obj *var        = FnParamAt(f->fn, param);
        f->saved[param] = MakeLocalVarUnique(TypeUnqualified(ObjType(var)));
        cc_prepend(f, Quote("$1 = $2;", CopyNode(f->saved[param]),
                            MakeParamRef(f->fn, ObjName(var))));
    }
    int count = NodeChildCount(n);
    for (int i = 0; i < count; i++)
        cc_save_params(f, NodeChildAt(n, i));
}

[[cccc::comptime]] void cc_start_returns(struct CcFn *f) {
    struct CcDecl d = cc_returns(f);
    if (!d.type || !f->checks)
        return;
    const char *names[3] = {"count", "byte_count", "bounds"};
    for (int i = 0; i < 3; i++)
        if (cc_has(d, names[i])) {
            cc_save_params(f, cc_arg(d, names[i], 0));
            if (i == 2)
                cc_save_params(f, cc_arg(d, names[i], 1));
        }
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
            cc_finish_runs(f, n);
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
    struct CcRun   *run   = kind == NK_ASSIGN ? cc_run_of(f, n) : 0;
    if (carry && (carry->lo || carry->alo))
        cc_assign_carry(f, n, carry);
    else if (run)
        cc_store_checked(f, run);
    else if (kind == NK_FUNCALL)
        cc_check_call(f, n);
    else if (kind == NK_RETURN && f->checks)
        cc_check_return(f, n);
    cc_finish_runs(f, n);
}

[[cccc::comptime]] Node *__cccc_checked_pass(Obj *fn) {
    if (!strncmp(ObjName(fn), "__cccc_", 7))
        return 0;
    const char *option = PluginOption("checked");
    struct CcFn f      = {fn};
    f.checks           = !option || strcmp(option, "off");
    int choices = cc_count_choices(FnBody(fn));
    f.joined    = __builtin_alloca(choices * sizeof *f.joined);
    f.held      = __builtin_alloca(choices * sizeof *f.held);
    f.carry     = __builtin_alloca((FnLocalCount(fn) + FnParamCount(fn) +
                                choices) *
                               sizeof *f.carry);
    f.saved = __builtin_alloca(FnParamCount(fn) * sizeof *f.saved);
    for (int i = 0; i < FnParamCount(fn); i++)
        f.saved[i] = 0;
    // Giving one condition a local can give another a range.
    do
        cc_find_carries(&f);
    while (cc_join(&f, FnBody(fn), 0));
    if (f.checks) {
        cc_hold_carries(&f);
        f.run = __builtin_alloca(cc_count_assigns(FnBody(fn)) * sizeof *f.run);
        cc_plan_inits(&f, FnBody(fn));
        cc_plan_statements(&f, FnBody(fn), false);
        cc_plan_rest(&f, FnBody(fn));
    }
    cc_start_returns(&f);
    // The parameters they do not name keep their own.
    for (int i = 0; cc_returns(&f).type && i < FnParamCount(fn); i++)
        if (!f.saved[i])
            f.saved[i] = MakeParamRef(fn, ObjName(FnParamAt(fn, i)));
    cc_walk(&f, FnBody(fn), CCU_ACCESS);
    cc_start_carries(&f);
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
