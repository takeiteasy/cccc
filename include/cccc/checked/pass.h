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

// Checks at calls and returns, and the pass. Part of <cccc/checked.h>.

#ifndef __CCCC_CHECKED_PASS_H
#define __CCCC_CHECKED_PASS_H

#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <cccc/reflection.h>

// ---- Calls and returns -----------------------------------------------------

// A call to one of the `dynamic_` casts.
[[cccc::comptime]] bool cc_is_dynamic(Node *call) {
    Node *callee = NodeLhs(call);
    return NodeKind(callee) == NK_VAR &&
           !strncmp(ObjName(NodeVarObj(callee)), "__cccc_dyn_", 11);
}

// The type of a temporary holding `value` as an argument.
[[cccc::comptime]] Type *cc_value_type(Node *value) {
    Type *type = NodeType(value);
    if (cc_is_array(type))
        return MakePointer(TypeBase(type));
    if (TypeKind(type) == TK_FUNC)
        return MakePointer(type);
    return TypeUnqualified(type);
}

// Whether two types are passed alike.
[[cccc::comptime]] bool cc_passes_as(Type *a, Type *b) {
    return (TypeKind(a) == TK_PTR) == (TypeKind(b) == TK_PTR) &&
           TypeSize(a) == TypeSize(b);
}

[[cccc::comptime]] bool cc_same_shape(Type *a, Type *b) {
    int n = TypeParamCount(a);
    if (n != TypeParamCount(b) ||
        !cc_passes_as(TypeReturnType(a), TypeReturnType(b)))
        return false;
    for (int i = 0; i < n; i++)
        if (!cc_passes_as(TypeParamAt(a, i), TypeParamAt(b, i)))
            return false;
    return true;
}

// A function the libc table has a row for, and which of its parameters are
// pointers.
struct CcLibcName {
    const char *name, *shape;
};

// Those that treat their buffer as bytes, not as a string, come first.
[[cccc::comptime]] const struct CcLibcName *cc_libc_name(int i) {
    static const struct CcLibcName names[CC_LIBC_ROWS] = {
        {"memcpy", "pp-"},
        {"memmove", "pp-"},
        {"memset", "p--"},
        {"memset_explicit", "p--"},
        {"wmemcpy", "pp-"},
        {"wmemmove", "pp-"},
        {"wmemset", "p--"},
        {"fread", "p--p"},
        {"fwrite", "p--p"},
        {"read", "-p-"},
        {"write", "-p-"},
        {"pread", "-p--"},
        {"pwrite", "-p--"},
        {"qsort", "p--p"},
        {"strncpy", "pp-"},
        {"wcsncpy", "pp-"},
        {"strxfrm", "pp-"},
        {"snprintf", "p-p"},
        {"vsnprintf", "p-p-"},
        {"swprintf", "p-p"},
        {"vswprintf", "p-p-"},
        {"fgets", "p-p"},
        {"fgetws", "p-p"},
        {"strftime", "p-pp"},
        {"mbstowcs", "pp-"},
        {"wcstombs", "pp-"},
        {"getcwd", "p-"},
        {"readlink", "pp-"},
        {"gethostname", "p-"},
        {"strcpy", "pp"},
        {"strcat", "pp"},
        {"strncat", "pp-"},
        {"wcscpy", "pp"},
        {"wcscat", "pp"},
    };
    return &names[i];
}

// The libc table's prototype for `fn`, or NULL: it has to be a function the
// program does not define, of the row's shape.
[[cccc::comptime]] Obj *cc_libc_row(Obj *fn, Type *have) {
    if (!ObjIsFunction(fn) || ObjIsStatic(fn) || FnBody(fn))
        return 0;
    const char *prefix = "__cccc_libc_", *name = ObjName(fn);
    char        full[64];
    int         length = 0;
    while (*prefix)
        full[length++] = *prefix++;
    while (*name && length < 63)
        full[length++] = *name++;
    full[length] = 0;
    Obj *row     = *name ? 0 : FindGlobal(full);
    return row && cc_same_shape(have, ObjType(row)) ? row : 0;
}

// Whether a libc function treats its buffer as bytes, not as a string.
[[cccc::comptime]] bool cc_raw_memory(const char *name) {
    for (int i = 0; i < 14; i++)
        if (!strcmp(name, cc_libc_name(i)->name))
            return true;
    return false;
}

// Whether a call to the libc function `name` sets its buffer to zeros.
[[cccc::comptime]] bool cc_zeroes(Node *call, const char *name) {
    long value = 0;
    return (!strcmp(name, "memset") || !strcmp(name, "memset_explicit") ||
            !strcmp(name, "wmemset")) &&
           cc_constant(CallArgAt(call, 1), &value) && !value;
}

// A function a call may reach: the one it names, or a libc function that the
// pointer it goes through is compared with as it runs.
struct CcCallee {
    Obj *row; // its prototype in the libc table, or NULL
    Obj *fn;  // what to compare the pointer with, or NULL
};

// Finds row `i`, and the function it is for, if this program declares it. Each
// lookup walks every global, so a function being rewritten does it once.
[[cccc::comptime]] bool cc_libc_find(struct CcFn *f, int i) {
    if (!f->libc_known[i]) {
        Obj *fn          = FindGlobal(cc_libc_name(i)->name);
        f->libc_known[i] = true;
        f->libc_fn[i]    = fn;
        f->libc_row[i]   = fn ? cc_libc_row(fn, ObjType(fn)) : 0;
    }
    return f->libc_row[i] != 0;
}

[[cccc::comptime]] bool cc_libc_shape(Type *type, const char *shape) {
    int n = TypeParamCount(type);
    for (int i = 0; i < n; i++)
        if (!shape[i] ||
            (shape[i] == 'p') != (TypeKind(TypeParamAt(type, i)) == TK_PTR))
            return false;
    return !shape[n];
}

// Lists what `call` may reach, the declared type itself first, in `to`, which
// has room for every row. Returns how many.
[[cccc::comptime]] int cc_callees(struct CcFn *f, Node *call, Type *type,
                                  struct CcCallee *to) {
    Obj *named = cc_named_callee(call);
    bool known = false;
    to[0]      = (struct CcCallee){named ? cc_libc_row(named, type) : 0, 0};
    if (NodeKind(call) == NK_BLOCK_CALL) // no libc function is a block
        return 1;
    for (int i = 0; !named && !known && i < CallArgCount(call); i++)
        known = cc_raw_roots(f, CallArgAt(call, i)) ||
                cc_open_source(f, CallArgAt(call, i));
    if (!known)
        return 1;
    int n = 1;
    for (int i = 0; i < CC_LIBC_ROWS; i++)
        if (cc_libc_shape(type, cc_libc_name(i)->shape) &&
            cc_libc_find(f, i) && cc_same_shape(type, ObjType(f->libc_row[i])))
            to[n++] = (struct CcCallee){f->libc_row[i], f->libc_fn[i]};
    return n;
}

// What an argument is checked against.
struct CcParam {
    struct CcDecl d;    // no type: nothing
    bool          raw;  // may use the whole of the object it is part of
    bool          ends; // may reach an ntarray's terminator
    bool          string; // may be given an unbounded string
};

// The bounds of parameter `i` of `callee`, the program's own or else libc's, if
// the argument's range can be known. `type` is what the call goes through.
[[cccc::comptime]] struct CcParam cc_parameter(struct CcFn *f, Node *call,
                                               Type *type,
                                               struct CcCallee *callee, int i) {
    struct CcParam p   = {{0, 0}, false, false, false};
    Obj           *row = callee->row;
    bool           nt  = false;
    if (i < TypeParamCount(type))
        p.d.type = TypeParamAt(type, i);
    if (callee->fn) {
        // Bounds on the pointer's type replace libc's, and need no comparison.
        if (cc_ranged(p.d) || i >= TypeParamCount(ObjType(callee->fn))) {
            p.d.type = 0;
            return p;
        }
        p.d.type = TypeParamAt(ObjType(callee->fn), i);
    }
    if (row && !cc_ranged(p.d) && i < TypeParamCount(ObjType(row)))
        p.d.type = TypeParamAt(ObjType(row), i);
    if (!cc_ranged(p.d)) {
        p.d.type = 0;
        return p;
    }
    if (row) {
        const char *name = ObjName(row) + 12; // past "__cccc_libc_"
        p.raw            = cc_raw_memory(name);
        // Zeroing an ntarray keeps its terminator.
        p.ends = !p.raw || TypeIsConst(TypeBase(p.d.type)) ||
                 (!i && cc_zeroes(call, name));
    }
    Node *arg = CallArgAt(call, i);
    p.string  = !cc_open_string(p.d) && cc_open_source(f, arg);
    if (!p.string &&
        (p.raw ? !cc_raw_roots(f, arg) : !cc_roots(f, arg, &nt)))
        p.d.type = 0;
    return p;
}

// The range of an argument, as one kind of parameter sees it: a row or member,
// or the whole object, with or without an ntarray's terminator.
struct CcTaken {
    Node           *lo, *hi, *end;
    struct CcString string;
    bool            chars;
};
#define CC_TAKES 3

[[cccc::comptime]] int cc_takes(struct CcParam *p) {
    return !p->raw ? 0 : p->ends ? 1 : 2;
}

// Fills in taken[kind] for `arg`, whose range is read by `*before`.
[[cccc::comptime]] void cc_take(struct CcFn *f, Node *arg, int kind,
                                bool string, struct CcTaken *taken,
                                Node **before) {
    struct CcTaken *t = &taken[kind];
    if (t->lo)
        return;
    bool nt = false;
    for (int i = 0; i < CC_TAKES; i++)
        // Reading one range may leave a temporary in the argument's place. It
        // then has the same range as every kind of parameter sees it.
        if (taken[i].lo && !cc_open_source(f, arg) &&
            !(kind ? cc_raw_roots(f, arg) : cc_roots(f, arg, &nt))) {
            *t = taken[i];
            return;
        }
    f->narrow = kind == 2;
    t->chars  = string && cc_string(f, arg, before, &t->string);
    cc_capture(f, arg, before, &t->lo, &t->hi, &t->end, kind != 0);
    t->string.lo  = t->lo;
    t->string.hi  = t->hi;
    t->string.end = t->end;
    f->narrow     = false;
}

// The libc table's prototype for the function `call` names, or NULL.
[[cccc::comptime]] Obj *cc_callee_row(Node *call, Type *type) {
    Obj *named = cc_named_callee(call);
    return named ? cc_libc_row(named, type) : 0;
}

// Works out what may touch a scan ahead of a call that ends some.
[[cccc::comptime]] Node *cc_settle_arguments(Node *call, Type *type) {
    Node *before = 0;
    for (int i = 0; i < CallArgCount(call); i++) {
        Node *arg = CallArgAt(call, i);
        if (!cc_has_effects(arg))
            continue;
        Node *held = MakeLocalVarUnique(cc_value_type(arg));
        before     = cc_then(before, MakeAssign(held, cc_move(arg)));
        CallSetArg(call, i, CopyNode(held));
    }
    if (cc_has_effects(NodeLhs(call))) {
        Node *target  = NodeLhs(call);
        Node *through = MakeLocalVarUnique(
            TypeKind(type) == TK_BLOCK ? TypeUnqualified(type)
                                       : MakePointer(type));
        before        = cc_then(before, MakeAssign(through, cc_move(target)));
        ReplaceNode(target, CopyNode(through));
    }
    return before;
}

// Arguments go into temporaries, left to right, each with its range; then the
// checks; then the call.
[[cccc::comptime]] void cc_check_call(struct CcFn *f, Node *call) {
    int  n       = CallArgCount(call);
    bool dynamic = cc_is_dynamic(call), nt = false;
    if (dynamic && !cc_certain(cc_roots(f, CallArgAt(call, 0), &nt)) &&
        !cc_open_source(f, CallArgAt(call, 0)))
        MacroErrorAt(call, "the pointer given to a dynamic_ cast has no known "
                           "bounds; use assume_");
    if (!f->checks)
        return;
    Type           *type = cc_callee(f->fn, call);
    struct CcCallee callee[1 + CC_LIBC_ROWS];
    int             found = cc_callees(f, call, type, callee), ncallee = 0;
    struct CcParam *param =
        __builtin_alloca((found * n + 1) * sizeof *param); // by callee
    for (int i = 0; i < found; i++) {
        struct CcParam *of   = &param[ncallee * n];
        bool            used = dynamic;
        for (int j = 0; j < n; j++) {
            of[j] = cc_parameter(f, call, type, &callee[i], j);
            if (of[j].d.type)
                used = true;
        }
        if (used)
            callee[ncallee++] = callee[i];
    }
    Obj  *row = f->nseen ? cc_callee_row(call, type) : 0;
    bool  fills = false;
    for (int i = 0; row && i < n; i++)
        if (i < TypeParamCount(ObjType(row)) && cc_fills(row, i))
            fills = true;
    bool prints = f->nseen && !row && n &&
                  cc_libc_effect(cc_named_callee(call)) == CCL_PRINTS;
    Node *reached = cc_forget_reached(f, call, type, row); // args yet unmoved
    Node *forget  = cc_forget_called(f, call);
    if (reached)
        forget = cc_then(forget, reached);
    if (!ncallee && !fills && !prints) {
        Node *settled = reached ? cc_settle_arguments(call, type) : 0;
        if (settled)
            forget = MakeComma(settled, forget);
        if (forget)
            ReplaceNode(call, MakeComma(forget, cc_move(call)));
        return;
    }
    if (ncallee && n > 127)
        MacroErrorAt(call, "too many arguments for parameter bounds");
    Node          **args   = __builtin_alloca(n * sizeof *args);
    Node           *before = 0, *checks = 0, *through = 0;
    struct CcTaken *taken  = __builtin_alloca(n * CC_TAKES * sizeof *taken);
    for (int i = 0; i < n * CC_TAKES; i++)
        taken[i] = (struct CcTaken){0};
    if (ncallee && callee[ncallee - 1].fn) {
        Node *target = NodeLhs(call);
        through      = MakeLocalVarUnique(MakePointer(type));
        before       = MakeAssign(through, cc_move(target));
        ReplaceNode(target, CopyNode(through));
    }
    for (int i = 0; i < n; i++) {
        for (int j = 0; j < ncallee; j++) {
            struct CcParam *p = &param[j * n + i];
            if (p->d.type || (dynamic && !i))
                cc_take(f, CallArgAt(call, i), cc_takes(p),
                        p->string || dynamic, &taken[i * CC_TAKES], &before);
        }
        Node *arg = CallArgAt(call, i);
        // A struct variable stays where it is, as no bounds name it: a va_list
        // cannot be assigned on every host.
        if (NodeKind(arg) == NK_VAR && TypeKind(NodeType(arg)) == TK_STRUCT) {
            args[i] = arg;
            continue;
        }
        args[i] = MakeLocalVarUnique(cc_value_type(arg));
        before  = cc_then(before, MakeAssign(args[i], cc_move(arg)));
        CallSetArg(call, i, CopyNode(args[i]));
    }
    struct CcScope scope   = {f->fn, 0, args};
    Node          *matched = 0;
    for (int j = ncallee - 1; j >= 0; j--) {
        Node *own = 0;
        for (int i = 0; i < n; i++) {
            struct CcParam *p = &param[j * n + i];
            struct CcTaken *t = &taken[i * CC_TAKES + cc_takes(p)];
            struct CcDecl   d = p->d;
            // A dynamic_ cast claims the bounds of its result.
            if (dynamic && !i)
                d.type = TypeReturnType(type);
            if (d.type && t->lo && cc_ranged(d))
                own = cc_then(own,
                              cc_covers(d, &scope, args[i], t->lo,
                                        p->ends ? t->end : t->hi, t->end,
                                        dynamic && !i,
                                        t->chars ? &t->string : 0));
        }
        // Two names can be one function, as memcpy and memmove are on macOS: the
        // first in the table is the one that counts.
        if (own && callee[j].fn)
            matched = MakeCond(
                Quote("(void (*)(void))($1) == (void (*)(void))($2)",
                      CopyNode(through), MakeVarRef(ObjName(callee[j].fn))),
                own, matched ? matched : Quote("(void)0"));
        else if (own)
            checks = own;
    }
    if (matched)
        checks = cc_then(checks, matched);
    Node *next   = cc_move(call);
    Node *writes = fills ? cc_write_scans(f, row, &scope) : 0;
    if (writes)
        next = MakeComma(writes, next);
    if (prints)
        next = cc_print_scans(f, next, args[0]);
    if (forget)
        next = MakeComma(forget, next);
    if (checks)
        next = MakeComma(checks, next);
    ReplaceNode(call, before ? MakeComma(before, next) : next);
}

// Whether `n` names only parameters that a function of `params` has.
[[cccc::comptime]] bool cc_params_exist(Node *n, int params) {
    if (NodeParamIndex(n) >= params)
        return false;
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        if (!cc_params_exist(kid[i], params))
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
    if (!d.type || !value)
        return;
    bool chars = !cc_open_string(d) && cc_open_source(f, value);
    if (!chars && !cc_roots(f, value, &nt))
        return;
    Node *before = 0, *lo = 0, *hi = 0, *end = 0;
    struct CcString string;
    if (chars)
        cc_string(f, value, &before, &string);
    cc_capture(f, value, &before, &lo, &hi, &end, false);
    value      = NodeLhs(ret);
    Node *held = MakeLocalVarUnique(TypeUnqualified(NodeType(value)));
    before     = cc_then(before, MakeAssign(held, cc_move(value)));
    struct CcScope scope = {f->fn, 0, f->saved};
    string.lo   = lo;
    string.hi   = hi;
    string.end  = end;
    Node *check = cc_covers(d, &scope, held, lo, hi, end, false,
                            chars ? &string : 0);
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
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        cc_save_params(f, kid[i]);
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

// ---- Casts -----------------------------------------------------------------

// A written cast to a type with bounds of its own, as through a typedef, is a
// store into a variable of that type. What `assume_` and `dynamic_` expand to
// is left alone, as is a cast that repeats its operand's bounds.
[[cccc::comptime]] bool cc_bind_casts(struct CcFn *f, Node *n) {
    bool changed = false;
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        if (cc_bind_casts(f, kid[i]))
            changed = true;
    if (NodeKind(n) != NK_CAST || !NodeIsExplicitCast(n))
        return changed;
    struct CcDecl to = {NodeType(n), 0};
    if (TypeKind(to.type) != TK_PTR || !cc_ranged(to))
        return changed;
    Node *from = NodeLhs(n);
    while (NodeKind(from) == NK_CAST && !NodeIsExplicitCast(from))
        from = NodeLhs(from);
    if (cc_helper_call(from))
        return changed;
    struct CcDecl have = cc_decl_of(f->fn, cc_root(from));
    if (cc_ranged(have) && cc_same_bounds(have, to))
        return changed;
    Node *held = MakeLocalVarUnique(TypeUnqualified(to.type));
    ReplaceNode(n, MakeComma(MakeAssign(held, cc_move(NodeLhs(n))),
                             CopyNode(held)));
    return true;
}

// ---- Function pointers -----------------------------------------------------

// A function pointer or block may not move into a type that declares other
// bounds for it. A written cast says the change is meant.
[[cccc::comptime]] void cc_check_signature(struct CcFn *f, Type *want,
                                            Node *value) {
    for (;;) {
        int kind = NodeKind(value);
        if ((kind == NK_CAST && !NodeIsExplicitCast(value)) || kind == NK_ADDR)
            value = NodeLhs(value);
        else if (kind == NK_COMMA || kind == NK_ASSIGN)
            value = NodeRhs(value);
        else
            break;
    }
    if (NodeKind(value) == NK_COND) {
        cc_check_signature(f, want, NodeThen(value));
        cc_check_signature(f, want, NodeElse(value));
        return;
    }
    if (NodeKind(value) == NK_CAST)
        return;
    Type *have = NodeKind(value) == NK_VAR && ObjIsFunction(NodeVarObj(value))
                     ? ObjType(NodeVarObj(value))
                     : cc_target_type(f->fn, value);
    have = cc_function_type(have);
    if (have && cc_signatures_differ(want, have))
        MacroErrorAt(value, "these function types declare different bounds; "
                            "a cast converts between them");
}

[[cccc::comptime]] void cc_check_signatures(struct CcFn *f, Node *n) {
    int   kind = NodeKind(n);
    Type *want = 0;
    if (kind == NK_ASSIGN) {
        want = cc_function_type(cc_target_type(f->fn, NodeLhs(n)));
        if (want)
            cc_check_signature(f, want, NodeRhs(n));
    } else if (cc_is_call(n) && !cc_helper_call(n)) {
        Type *callee = cc_callee(f->fn, n);
        for (int i = 0; i < TypeParamCount(callee) && i < CallArgCount(n);
             i++) {
            want = cc_function_type(TypeParamAt(callee, i));
            if (want)
                cc_check_signature(f, want, CallArgAt(n, i));
        }
    } else if (kind == NK_RETURN && NodeLhs(n)) {
        want = cc_function_type(TypeReturnType(ObjType(f->fn)));
        if (want)
            cc_check_signature(f, want, NodeLhs(n));
    }
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        cc_check_signatures(f, kid[i]);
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

// The row `address` leads through, if its elements can be checked for it.
[[cccc::comptime]] Node *cc_row_under(Node *address) {
    Node *root = cc_root(address);
    return NodeKind(root) == NK_DEREF && cc_is_array(NodeType(root))
               ? root
               : 0;
}

[[cccc::comptime]] void cc_walk(struct CcFn *f, Node *n, int use) {
    int kind = NodeKind(n);
    if (kind == NK_ADD || kind == NK_SUB)
        cc_check_arithmetic(f->fn, n);

    if (f->checks && kind == NK_ASSIGN && NodeKind(NodeLhs(n)) == NK_DEREF &&
        cc_scalar(NodeType(NodeLhs(n)))) {
        Node *address = NodeLhs(NodeLhs(n));
        if (cc_guards_terminator(f, cc_root(address)) &&
            (cc_may_be_open(f, cc_root(address)) ||
             !cc_constant_inside(f, address,
                                 TypeSize(NodeType(NodeLhs(n)))))) {
            Node *at = 0, *value = 0;
            int   ends   = cc_ends_scans(f, n);
            bool  making = f->making;
            Type *type   = NodeType(NodeLhs(n));
            f->under     = cc_row_under(address);
            f->making    = false; // its value may store elsewhere
            cc_walk(f, address, CCU_ACCESS);
            cc_walk(f, NodeRhs(n), CCU_ACCESS);
            f->making = making;
            cc_store(f, n, &at, &value);
            if (ends == CCS_CUT)
                cc_step_after(n, cc_cut_scans(f, CopyNode(at), CopyNode(value),
                                              TypeSize(type)));
            else if (ends)
                cc_forget_after(f, n);
            cc_finish_runs(f, n);
            return;
        }
    }

    int inner = CCU_ACCESS;
    if (kind == NK_ADDR)
        inner = NodeIsRmwAddress(n) ? CCU_UPDATE : CCU_ADDRESS;
    else if (kind == NK_MEMBER)
        inner = use;
    bool pure = f->calls && kind == NK_ASSIGN &&
                !cc_has_effects(NodeLhs(n));
    bool  making = f->making;
    int   ends   = kind == NK_ASSIGN ? cc_ends_scans(f, n) : CCS_NOTHING;
    Node *lvalue = kind == NK_ASSIGN ? NodeLhs(n) : 0;
    if (kind == NK_ASSIGN)
        f->making = false; // its value may store elsewhere
    else if (f->nseen && cc_is_init(n))
        f->making = true;
    Node *through = cc_forget_through(f, n);
    CC_CHILDREN(n, count, kid);
    Node *under = f->under;
    if (kind == NK_DEREF && use != CCU_ADDRESS)
        f->under = cc_row_under(NodeLhs(n));
    for (int i = 0; i < count; i++)
        cc_walk(f, kid[i], inner);
    f->under  = under;
    f->making = making;

    // An update stores through a temporary, so its address cannot reach an
    // ntarray's terminator.
    // The access through a row covers it, so only its own is left to check.
    if (f->checks && kind == NK_DEREF && use != CCU_ADDRESS && n != under)
        cc_check_deref(f, n, use == CCU_ACCESS);
    struct CcCarry *carry = cc_assigns(f, n);
    struct CcRun   *run   = kind == NK_ASSIGN ? cc_run_of(f, n) : 0;
    bool            moved = kind == NK_ASSIGN && !cc_steps(n);
    Node           *ahead = 0; // what it does to the ranges others can change
    if (kind == NK_ASSIGN)
        ahead = cc_forget_aliases(f, n, pure);
    else if (f->calls &&
             (kind == NK_CAS || kind == NK_EXCH || kind == NK_ASTORE ||
              kind == NK_ALOAD || kind == NK_FENCE))
        ahead = cc_forget_all(f);
    if (kind == NK_ASSIGN && !run && !carry && !cc_steps(n))
        cc_drop_kept(f, n);
    else if (carry && (carry->lo || carry->alo || carry->selem))
        cc_assign_carry(f, n, carry);
    else if (run)
        cc_store_checked(f, run);
    else if (cc_is_call(n))
        cc_check_call(f, n);
    else if (kind == NK_RETURN && f->checks)
        cc_check_return(f, n);
    if (kind == NK_RETURN)
        cc_settle_return(f, n);
    if (moved && !run) // a checked store forgets its own
        cc_forget_seen(f, n);
    if (kind == NK_ASSIGN) {
        Node *late = cc_mark_late(f, n);
        if (late)
            ahead = cc_then(ahead, late);
    }
    if (ahead)
        ReplaceNode(n, MakeComma(ahead, cc_move(n)));
    if (ends == CCS_CUT)
        cc_cut_after(f, n, lvalue);
    else if (ends == CCS_FORGET)
        cc_forget_after(f, n);
    else if (through)
        cc_step_after(n, through);
    cc_finish_runs(f, n);
}

[[cccc::comptime]] Node *__cccc_checked_pass(Obj *fn) {
    if (!strncmp(ObjName(fn), "__cccc_", 7))
        return 0;
    const char *option = PluginOption("checked");
    struct CcFn f      = {fn};
    f.checks           = !option || strcmp(option, "off");
    if (f.checks)
        cc_check_fills(FnBody(fn));
    int choices = cc_count_choices(FnBody(fn));
    for (Obj *at = fn; at; at = FnParent(at))
        f.nlocal += FnLocalCount(at);
    CC_MAP(f.locals, f.nlocal);
    f.local  = __builtin_alloca(f.nlocal * sizeof *f.local);
    f.nlocal = 0;
    for (Obj *at = fn; at; at = FnParent(at)) {
        int count = FnLocalCount(at);
        for (int i = 0; i < count; i++) {
            Obj *var = FnLocalAt(at, i);
            cc_map_add(&f.locals, var, 1);
            if (at == fn)
                f.local[f.nlocal++] = var;
        }
    }
    // The locals, parameters and chosen values that may take a range.
    int values = f.nlocal + FnParamCount(fn) + choices;
    f.held  = __builtin_alloca(choices * sizeof *f.held);
    f.carry = __builtin_alloca(values * sizeof *f.carry);
    CC_MAP(f.chosen, choices);
    CC_MAP(f.carried, values);
    f.saved = __builtin_alloca(FnParamCount(fn) * sizeof *f.saved);
    for (int i = 0; i < FnParamCount(fn); i++)
        f.saved[i] = 0;
    // Giving one condition a local can give another a range.
    cc_find_carries(&f);
    cc_check_region(&f, FnBody(fn)); // before the tree is rewritten
    cc_check_signatures(&f, FnBody(fn));
    if (f.checks && cc_bind_casts(&f, FnBody(fn)))
        cc_find_carries(&f);
    while (cc_join(&f, FnBody(fn), 0))
        cc_find_carries(&f);
    if (f.checks) {
        cc_hold_carries(&f);
        int runs = cc_count_stores(&f, FnBody(fn));
        f.run    = __builtin_alloca(runs * sizeof *f.run);
        f.live   = __builtin_alloca(runs * sizeof *f.live);
        CC_MAP(f.bystore, runs);
        CC_MAP(f.byanchor, runs);
        CC_MAP(f.watch, CC_KEYS * runs);
        f.wide = __builtin_alloca(runs * sizeof *f.wide);
        f.kept = __builtin_alloca(runs * sizeof *f.kept);
        CC_MAP(f.held_slot, runs);
        cc_find_taken(&f, FnBody(fn), false);
        f.taken = __builtin_alloca(f.ntaken * sizeof *f.taken);
        CC_MAP(f.taken_slot, f.ntaken);
        f.ntaken = 0;
        cc_find_taken(&f, FnBody(fn), false);
        cc_find_kept(&f, FnBody(fn));
        if (f.nkept) {
            CC_MAP(f.slot_at, cc_file_slots(&f, FnBody(fn)));
            cc_file_slots(&f, FnBody(fn));
        }
        cc_plan_inits(&f, FnBody(fn));
        if (f.nshared) { // a write seldom joins more than two
            f.joins = 2 * cc_count_assigns(FnBody(fn));
            CC_MAP(f.joined, f.joins);
        }
        cc_plan_statements(&f, FnBody(fn), false);
        cc_plan_rest(&f, FnBody(fn));
        cc_plan_declarations(&f, FnBody(fn));
        cc_index_anchors(&f);
        if (f.nshared) {
            CC_MAP(f.named, 2 * CC_KEYS * f.nshared);
            cc_file_shared(&f);
            cc_find_late(&f, FnBody(fn));
            CC_MAP(f.late, f.nlate);
            f.nlate = 0;
            cc_find_late(&f, FnBody(fn));
            cc_want_allocated(&f);
            cc_hold_late(&f);
        }
        int strings = cc_find_seen(&f, FnBody(fn));
        f.seen      = __builtin_alloca(strings * sizeof *f.seen);
        CC_MAP(f.scanned, strings);
        CC_MAP(f.seen_at, strings);
        if (strings)
            cc_find_seen(&f, FnBody(fn));
    }
    // A carried local starts in five steps at most; a kept slot and a saved
    // parameter in one, as do the count of calls and the scans.
    f.step = __builtin_alloca((5 * f.ncarry + f.nkept +
                               FnParamCount(fn) + 2) *
                              sizeof *f.step);
    cc_start_seen(&f);
    cc_start_returns(&f);
    // The parameters they do not name keep their own.
    for (int i = 0; cc_returns(&f).type && i < FnParamCount(fn); i++)
        if (!f.saved[i])
            f.saved[i] = MakeParamRef(fn, ObjName(FnParamAt(fn, i)));
    cc_walk(&f, FnBody(fn), CCU_ACCESS);
    cc_settle_end(&f);
    cc_start_carries(&f);
    cc_start_kept(&f);
    cc_place_steps(&f);
    return 0;
}

// Called once per input that includes this.
[[cccc::comptime]] void __cccc_checked_install(void) {
    static bool installed;
    if (installed)
        return;
    installed = true;
    const char *calls = PluginOption("checked-calls");
    if (calls && strcmp(calls, "warn") && strcmp(calls, "error"))
        MacroErrorAt(0, "--plugin-opt=checked-calls is warn or error, not '%s'",
                     calls);
    RegisterPass(PASS_FUNCTION, __cccc_reflect(__cccc_checked_pass));
    RegisterPass(PASS_VARIABLE, __cccc_reflect(__cccc_checked_statics));
}
__cccc_checked_install();

#endif // __CCCC_CHECKED_PASS_H
