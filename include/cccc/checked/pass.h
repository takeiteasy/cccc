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

// The libc table's prototype for a call, or NULL: the callee has to be a
// function the program does not define, of the row's shape.
[[cccc::comptime]] Obj *cc_libc_row(Node *call) {
    Node *target = NodeLhs(call);
    if (NodeKind(target) != NK_VAR)
        return 0;
    Obj *callee = NodeVarObj(target);
    if (!ObjIsFunction(callee) || ObjIsStatic(callee) || FnBody(callee))
        return 0;
    const char *prefix = "__cccc_libc_", *name = ObjName(callee);
    char        full[64];
    int         length = 0;
    while (*prefix)
        full[length++] = *prefix++;
    while (*name && length < 63)
        full[length++] = *name++;
    full[length] = 0;
    Obj *row     = *name ? 0 : FindGlobal(full);
    if (!row)
        return 0;
    Type *have = cc_callee(0, call), *want = ObjType(row);
    if (TypeParamCount(have) != TypeParamCount(want) ||
        !cc_passes_as(TypeReturnType(have), TypeReturnType(want)))
        return 0;
    for (int i = 0; i < TypeParamCount(have); i++)
        if (!cc_passes_as(TypeParamAt(have, i), TypeParamAt(want, i)))
            return 0;
    return row;
}

// Whether a libc function treats its buffer as bytes, not as a string.
[[cccc::comptime]] bool cc_raw_memory(const char *name) {
    const char *names[14] = {"memcpy",  "memmove", "memset",   "memset_explicit",
                             "wmemcpy", "wmemmove", "wmemset", "fread",
                             "fwrite",  "read",     "write",   "pread",
                             "pwrite",  "qsort"};
    for (int i = 0; i < 14; i++)
        if (!strcmp(name, names[i]))
            return true;
    return false;
}

// Whether a libc call sets its buffer to zeros.
[[cccc::comptime]] bool cc_zeroes(Node *call) {
    const char *name  = ObjName(NodeVarObj(NodeLhs(call)));
    long        value = 0;
    return (!strcmp(name, "memset") || !strcmp(name, "memset_explicit") ||
            !strcmp(name, "wmemset")) &&
           cc_constant(CallArgAt(call, 1), &value) && !value;
}

// What an argument is checked against.
struct CcParam {
    struct CcDecl d;    // no type: nothing
    bool          raw;  // may use the whole of the object it is part of
    bool          ends; // may reach an ntarray's terminator
    bool          string; // may be given an unbounded string
};

// The bounds of parameter `i`, the program's own or else libc's, if the
// argument's range can be known.
[[cccc::comptime]] struct CcParam cc_parameter(struct CcFn *f, Node *call,
                                               int i) {
    Type          *callee = cc_callee(f->fn, call);
    struct CcParam p      = {{0, 0}, false, false, false};
    bool           nt     = false;
    if (i < TypeParamCount(callee))
        p.d.type = TypeParamAt(callee, i);
    Obj *row = cc_libc_row(call);
    if (row && !cc_ranged(p.d) && i < TypeParamCount(ObjType(row)))
        p.d.type = TypeParamAt(ObjType(row), i);
    if (!cc_ranged(p.d)) {
        p.d.type = 0;
        return p;
    }
    if (row) {
        p.raw  = cc_raw_memory(ObjName(NodeVarObj(NodeLhs(call))));
        p.ends = !p.raw || TypeIsConst(TypeBase(p.d.type));
    }
    Node *arg = CallArgAt(call, i);
    p.string  = !cc_open_string(p.d) && cc_open_source(f, arg);
    if (!p.string &&
        (p.raw ? !cc_raw_roots(f, arg) : !cc_roots(f, arg, &nt)))
        p.d.type = 0;
    return p;
}

// A callee may shorten a string it can write to, so its scan is not kept.
[[cccc::comptime]] Node *cc_forget_passed(struct CcFn *f, Node *call) {
    if (!f->nseen || cc_helper_call(call))
        return 0;
    Type *callee = cc_callee(f->fn, call);
    Node *forget = 0;
    for (int i = 0; i < CallArgCount(call) && i < TypeParamCount(callee);
         i++) {
        Type          *type = TypeParamAt(callee, i);
        struct CcSeen *seen = cc_seen_of(f, cc_root(CallArgAt(call, i)));
        if (seen && TypeKind(type) == TK_PTR && !TypeIsConst(TypeBase(type)))
            forget = cc_then(forget,
                             Quote("($1 = 0)", CopyNode(seen->from)));
    }
    return forget;
}

// Arguments go into temporaries, left to right, each with its range; then the
// checks; then the call.
[[cccc::comptime]] void cc_check_call(struct CcFn *f, Node *call) {
    int  n       = CallArgCount(call);
    bool dynamic = cc_is_dynamic(call), nt = false, checked = dynamic;
    if (dynamic && !cc_roots(f, CallArgAt(call, 0), &nt) &&
        !cc_open_source(f, CallArgAt(call, 0)))
        MacroErrorAt(call, "the pointer given to a dynamic_ cast has no known "
                           "bounds; use assume_");
    for (int i = 0; i < n; i++)
        if (cc_parameter(f, call, i).d.type)
            checked = true;
    if (!f->checks)
        return;
    Node *forget = cc_forget_passed(f, call); // before the arguments move
    if (!checked) {
        if (forget)
            ReplaceNode(call, MakeComma(forget, cc_move(call)));
        return;
    }
    if (n > 127)
        MacroErrorAt(call, "too many arguments for parameter bounds");
    Node          *args[127], *lo[127], *hi[127], *end[127];
    struct CcParam  param[127];
    struct CcString string[127];
    bool            chars[127];
    Node          *before = 0, *checks = 0;
    for (int i = 0; i < n; i++) {
        Node *arg = CallArgAt(call, i);
        lo[i]     = 0;
        param[i]  = cc_parameter(f, call, i);
        // Zeroing an ntarray keeps its terminator.
        if (!i && param[i].raw && cc_zeroes(call))
            param[i].ends = true;
        f->narrow = param[i].raw && !param[i].ends;
        chars[i]  = false;
        if (param[i].d.type || (dynamic && !i)) {
            if (param[i].string || (dynamic && !i))
                chars[i] = cc_string(f, arg, &before, &string[i]);
            cc_capture(f, arg, &before, &lo[i], &hi[i], &end[i], param[i].raw);
            string[i].lo  = lo[i];
            string[i].hi  = hi[i];
            string[i].end = end[i];
        }
        arg     = CallArgAt(call, i);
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
    struct CcScope scope = {f->fn, 0, args};
    for (int i = 0; i < n; i++) {
        struct CcDecl d     = param[i].d;
        Node         *value = args[i];
        // A dynamic_ cast claims the bounds of its result.
        if (dynamic && !i)
            d.type = TypeReturnType(cc_callee(f->fn, call));
        if (lo[i] && cc_ranged(d))
            checks = cc_then(
                checks,
                cc_covers(d, &scope, value, lo[i],
                          param[i].ends ? end[i] : hi[i], end[i],
                          dynamic && !i, chars[i] ? &string[i] : 0));
    }
    Node *next = cc_move(call);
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

// A function pointer may not move into a type that declares other bounds for
// it. A written cast says the change is meant.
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
    } else if (kind == NK_FUNCALL && !cc_helper_call(n)) {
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
            f->under = cc_row_under(address);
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
    CC_CHILDREN(n, count, kid);
    Node *under = f->under;
    if (kind == NK_DEREF && use != CCU_ADDRESS)
        f->under = cc_row_under(NodeLhs(n));
    for (int i = 0; i < count; i++)
        cc_walk(f, kid[i], inner);
    f->under = under;

    // An update stores through a temporary, so its address cannot reach an
    // ntarray's terminator.
    // The access through a row covers it, so only its own is left to check.
    if (f->checks && kind == NK_DEREF && use != CCU_ADDRESS && n != under)
        cc_check_deref(f, n, use == CCU_ACCESS);
    struct CcCarry *carry = cc_assigns(f, n);
    struct CcRun   *run   = kind == NK_ASSIGN ? cc_run_of(f, n) : 0;
    bool            moved = kind == NK_ASSIGN && !cc_steps(n);
    if (kind == NK_ASSIGN && !run && !carry && !cc_steps(n))
        cc_drop_kept(f, n);
    else if (carry && (carry->lo || carry->alo || carry->selem))
        cc_assign_carry(f, n, carry);
    else if (run)
        cc_store_checked(f, run);
    else if (kind == NK_FUNCALL)
        cc_check_call(f, n);
    else if (kind == NK_RETURN && f->checks)
        cc_check_return(f, n);
    if (moved && !run) // a checked store forgets its own
        cc_forget_seen(f, n);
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
        cc_plan_inits(&f, FnBody(fn));
        cc_plan_statements(&f, FnBody(fn), false);
        cc_plan_rest(&f, FnBody(fn));
        cc_plan_declarations(&f, FnBody(fn));
        cc_index_anchors(&f);
        f.kept = __builtin_alloca(runs * sizeof *f.kept);
        CC_MAP(f.held_slot, runs);
        cc_find_taken(&f, FnBody(fn), false);
        f.taken = __builtin_alloca(f.ntaken * sizeof *f.taken);
        CC_MAP(f.taken_slot, f.ntaken);
        f.ntaken = 0;
        cc_find_taken(&f, FnBody(fn), false);
        cc_find_kept(&f, FnBody(fn));
        f.seen = __builtin_alloca(values * sizeof *f.seen);
        CC_MAP(f.scanned, values);
        cc_find_seen(&f, FnBody(fn));
        for (int i = 0; i < f.ncarry; i++)
            if (f.carry[i].selem)
                cc_add_seen(&f, f.carry[i].var);
    }
    // A carried local starts in five steps at most; a kept slot, a scan and a
    // saved parameter in one.
    f.step = __builtin_alloca((5 * f.ncarry + f.nkept + f.nseen +
                               FnParamCount(fn)) *
                              sizeof *f.step);
    cc_start_returns(&f);
    // The parameters they do not name keep their own.
    for (int i = 0; cc_returns(&f).type && i < FnParamCount(fn); i++)
        if (!f.saved[i])
            f.saved[i] = MakeParamRef(fn, ObjName(FnParamAt(fn, i)));
    cc_walk(&f, FnBody(fn), CCU_ACCESS);
    cc_start_carries(&f);
    cc_start_kept(&f);
    cc_start_seen(&f);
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
