/*
 CCCC: Comprehensive C Compiler Companion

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

// Checked regions: stretches of source where only checked pointers and arrays
// may be used. See docs/checked-pointers-regions.md. Part of <cccc/checked.h>.

#ifndef __CCCC_CHECKED_REGIONS_H
#define __CCCC_CHECKED_REGIONS_H

#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <cccc/reflection.h>

// ---- Spellings -------------------------------------------------------------

[[cccc::comptime(pragma("cccc", "checked"))]]
Token *__cccc_pragma_checked(TokCursor *args, Token *body) {
    return TokMarkRegion(body, "checked", 1);
}

[[cccc::comptime(pragma("cccc", "unchecked"))]]
Token *__cccc_pragma_unchecked(TokCursor *args, Token *body) {
    return TokMarkRegion(body, "checked", 0);
}

[[cccc::comptime(pragma("CHECKED_SCOPE", "on"), pragma("CHECKED_SCOPE", "ON"))]]
Token *__cccc_scope_on(TokCursor *args) {
    RegionSet("checked", 1);
    return TokRest(args);
}

[[cccc::comptime(pragma("CHECKED_SCOPE", "off"),
                 pragma("CHECKED_SCOPE", "OFF"))]]
Token *__cccc_scope_off(TokCursor *args) {
    RegionSet("checked", 0);
    return TokRest(args);
}

[[cccc::comptime(pragma("CHECKED_SCOPE", "push"))]]
Token *__cccc_scope_push(TokCursor *args) {
    RegionPush("checked");
    return TokRest(args);
}

[[cccc::comptime(pragma("CHECKED_SCOPE", "pop"))]]
Token *__cccc_scope_pop(TokCursor *args) {
    RegionPop("checked");
    return TokRest(args);
}

// ---- Reports ---------------------------------------------------------------

// `message` has one %s, for `name`.
[[cccc::comptime]] void cc_violation(Node *at, const char *message,
                                     const char *name) {
    if (NodeRegion(at, "unsafe"))
        return;
    const char *mode = PluginOption("checked-regions");
    if (mode && !strcmp(mode, "warn"))
        MacroUserWarningAt(at, message, name);
    else
        MacroErrorAt(at, message, name);
}

// ---- Declarations ----------------------------------------------------------

[[cccc::comptime]] void cc_region_pointer(struct CcDecl d, Node *at,
                                          const char *name) {
    if (TypeKind(d.type) != TK_PTR || TypeKind(TypeBase(d.type)) == TK_FUNC)
        return;
    int kind = cc_kind(d);
    if (!kind)
        cc_violation(at,
                     "'%s': an unchecked pointer in a checked region; declare "
                     "it @single, @array or @ntarray (auto keeps none)",
                     name);
    else if (kind != CCK_SINGLE && !cc_has(d, "count") &&
             !cc_has(d, "byte_count") && !cc_has(d, "bounds") &&
             !cc_param_bound(d))
        cc_violation(at,
                     "'%s': no bounds in a checked region; add @count, "
                     "@byte_count or @bounds(unknown)",
                     name);
}

[[cccc::comptime(region("checked", "checked", "unchecked"))]] void
__cccc_region_declaration(AttrTarget *target) {
    Token *where = AttrTargetToken(target);
    if (cc_own(target) || AttrTargetKind(target) == ATTR_TARGET_FUNCTION ||
        TokFromSystemMacro(where))
        return;
    struct CcDecl d = {AttrTargetType(target), AttrTargetMember(target)};
    if (d.member && d.type != MemberType(d.member))
        d.member = 0;
    Node       *at   = SetToken(MakeIntLiteral(0), where);
    const char *name = __cccc_target_name(target);
    if (cc_is_array(d.type)) {
        // jmp_buf and its like, which cannot be written checked.
        if (TypeInSystemHeader(d.type))
            return;
        if (!cc_flags(d))
            cc_violation(at,
                         "'%s': an unchecked array in a checked region; write "
                         "_Checked[N] or _Nt_checked[N]",
                         name);
        while (cc_is_array(d.type)) {
            d.type   = TypeBase(d.type);
            d.member = 0;
        }
    }
    cc_region_pointer(d, at, name);
}

// ---- Casts and conversions -------------------------------------------------

[[cccc::comptime]] bool cc_null(Node *n) {
    while (NodeKind(n) == NK_CAST)
        n = NodeLhs(n);
    long value = 0;
    return cc_constant(n, &value) && !value;
}

// A call to one of the library's helpers, which the bounds casts expand to.
[[cccc::comptime]] bool cc_helper_call(Node *n) {
    return NodeKind(n) == NK_FUNCALL && NodeKind(NodeLhs(n)) == NK_VAR &&
           !strncmp(ObjName(NodeVarObj(NodeLhs(n))), "__cccc_", 7);
}

// Whether `value` may become a checked pointer: a written cast is judged where
// it is written.
[[cccc::comptime]] bool cc_sound(struct CcFn *f, Node *value) {
    for (;;) {
        int kind = NodeKind(value);
        if (cc_null(value))
            return true;
        if (kind == NK_CAST && NodeIsExplicitCast(value))
            return true;
        if (kind == NK_CAST || kind == NK_ASSIGN)
            value = NodeLhs(value);
        else if (kind == NK_COMMA)
            value = NodeRhs(value);
        else if (kind == NK_STMT_EXPR && NodeChildCount(value)) {
            Node *last = NodeChildAt(value, NodeChildCount(value) - 1);
            if (NodeKind(last) != NK_EXPR_STMT)
                return false;
            value = NodeLhs(last);
        } else if (kind == NK_ADD || kind == NK_SUB) {
            int left = TypeKind(NodeType(NodeLhs(value)));
            value    = left == TK_PTR || left == TK_ARRAY || left == TK_VLA
                           ? NodeLhs(value)
                           : NodeRhs(value);
        } else
            break;
    }
    if (NodeKind(value) == NK_COND)
        return cc_sound(f, NodeThen(value)) && cc_sound(f, NodeElse(value));
    bool nt = false;
    return NodeKind(value) == NK_ADDR || cc_is_array(NodeType(value)) ||
           cc_decl_of(f->fn, value).type || cc_allocates(value) ||
           cc_certain(cc_roots(f, value, &nt));
}

// `value` moving into what `to` declares.
[[cccc::comptime]] void cc_region_into(struct CcFn *f, struct CcDecl to,
                                       Node *value) {
    if (to.type && TypeKind(to.type) == TK_PTR &&
        TypeKind(TypeBase(to.type)) != TK_FUNC && cc_kind(to) &&
        !cc_unknown(to) && !cc_sound(f, value))
        cc_violation(value,
                     "an unchecked pointer becomes checked in a checked "
                     "region; use an assume_ or dynamic_ cast%s",
                     "");
}

[[cccc::comptime]] void cc_region_cast(Node *n) {
    Type *to   = NodeType(n);
    Node *from = NodeLhs(n);
    while (NodeKind(from) == NK_CAST && !NodeIsExplicitCast(from))
        from = NodeLhs(from);
    if (TypeKind(to) == TK_PTR && TypeKind(TypeBase(to)) != TK_FUNC &&
        !cc_null(from) && !cc_helper_call(from) && !cc_allocates(from))
        cc_violation(n,
                     "a cast to a pointer type in a checked region; use an "
                     "assume_ or dynamic_ cast%s",
                     "");
}

[[cccc::comptime]] bool cc_array_literal(Node *n) {
    return NodeKind(n) == NK_VAR && ObjIsCompoundLiteral(NodeVarObj(n)) &&
           cc_is_array(NodeType(n)) && !TypeInSystemHeader(NodeType(n));
}

[[cccc::comptime]] void cc_region_literal(Node *n) {
    cc_violation(n,
                 "an unchecked array literal in a checked region; name a "
                 "_Checked array instead%s",
                 "");
}

// The initializer expression `n` of a variable of static storage.
[[cccc::comptime]] void cc_region_static(Node *n) {
    if (NodeRegion(n, "checked") && !TokFromSystemMacro(TokenFromNode(n))) {
        if (NodeKind(n) == NK_CAST && NodeIsExplicitCast(n))
            cc_region_cast(n);
        else if (cc_array_literal(n))
            cc_region_literal(n);
    }
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        cc_region_static(kid[i]);
}

[[cccc::comptime]] void cc_region_initializer(Obj *var) {
    int    count = VarInitExprs(var, 0, 0);
    Node **expr  = __builtin_malloc(count * sizeof *expr); // may be a big table
    if (count)
        VarInitExprs(var, expr, count);
    for (int i = 0; i < count; i++)
        cc_region_static(expr[i]);
    __builtin_free(expr);
}

// ---- Calls into unchecked code ---------------------------------------------

struct CcTrusted {
    Obj              *fn;
    struct CcTrusted *next;
};

// Whether `fn` is marked @trusted, which `mark` makes it.
[[cccc::comptime]] bool cc_is_trusted(Obj *fn, bool mark) {
    static struct CcTrusted *list;
    for (struct CcTrusted *t = list; t; t = t->next)
        if (t->fn == fn)
            return true;
    if (mark) {
        struct CcTrusted *t = __builtin_malloc(sizeof *t);
        t->fn   = fn;
        t->next = list;
        list    = t;
    }
    return mark;
}

// Before the body, so the functions of a struct see each other's mark.
[[cccc::comptime(attribute("trusted"), before_body)]] void
__cccc_attr_trusted(AttrTarget *target) {
    if (AttrTargetKind(target) != ATTR_TARGET_FUNCTION)
        MacroErrorAt(0, "'%s': [[cccc::trusted]] goes on a function",
                     __cccc_target_name(target));
    cc_is_trusted(AttrTargetObj(target), true);
}

[[cccc::comptime]] bool cc_plain_pointer(Type *type) {
    struct CcDecl d = {type, 0};
    return TypeKind(type) == TK_PTR && TypeKind(TypeBase(type)) != TK_FUNC &&
           !cc_kind(d);
}

// Reports a call from a region that leaves checked code. One through a pointer
// has no declaration to mark @trusted.
[[cccc::comptime]] void cc_region_call(struct CcFn *f, Node *call) {
    const char *mode = PluginOption("checked-calls");
    Node       *to   = NodeLhs(call);
    if (!mode || NodeKind(to) != NK_VAR || !ObjIsFunction(NodeVarObj(to)) ||
        ObjInSystemHeader(NodeVarObj(to)) || cc_is_trusted(NodeVarObj(to), false))
        return;
    bool        warn   = !strcmp(mode, "warn");
    const char *name   = ObjName(NodeVarObj(to));
    Type       *callee = cc_callee(f->fn, call);
    int         plain  = 0; // the first plain parameter, from 1
    bool        passed = false;
    for (int i = 0; i < TypeParamCount(callee) && i < CallArgCount(call); i++) {
        if (!cc_plain_pointer(TypeParamAt(callee, i)))
            continue;
        if (!plain)
            plain = i + 1;
        Node         *arg  = CallArgAt(call, i);
        struct CcDecl from = cc_decl_of(f->fn, cc_root(arg));
        if (!from.type || (!cc_kind(from) && !cc_flags(from)))
            continue;
        passed = true;
        const char *message = "a checked pointer passed to unchecked parameter "
                              "%d of '%s' loses its bounds";
        if (warn)
            MacroUserWarningAt(arg, message, i + 1, name);
        else
            MacroErrorAt(arg, message, i + 1, name);
    }
    if (passed || (!plain && !cc_plain_pointer(TypeReturnType(callee))))
        return;
    const char *message =
        plain ? "a call to '%s', which takes an unchecked pointer; check its "
                "declaration or mark it @trusted"
              : "a call to '%s', which returns an unchecked pointer; check its "
                "declaration or mark it @trusted";
    if (warn)
        MacroUserWarningAt(call, message, name);
    else
        MacroErrorAt(call, message, name);
}

[[cccc::comptime]] void cc_region_node(struct CcFn *f, Node *n) {
    int kind = NodeKind(n);
    if (kind == NK_CAST && NodeIsExplicitCast(n)) {
        cc_region_cast(n);
    } else if (kind == NK_ASSIGN) {
        cc_region_into(f, cc_decl_of(f->fn, NodeLhs(n)), NodeRhs(n));
    } else if (cc_is_call(n) && !cc_helper_call(n)) {
        Type *callee = cc_callee(f->fn, n);
        for (int i = 0; i < TypeParamCount(callee) && i < CallArgCount(n);
             i++) {
            struct CcDecl to = {TypeParamAt(callee, i), 0};
            cc_region_into(f, to, CallArgAt(n, i));
        }
        cc_region_call(f, n);
    } else if (kind == NK_RETURN && NodeLhs(n)) {
        struct CcDecl to = {TypeReturnType(ObjType(f->fn)), 0};
        cc_region_into(f, to, NodeLhs(n));
    } else if (cc_array_literal(n) && NodeVarObj(n) != f->literal) {
        f->literal = NodeVarObj(n);
        cc_region_literal(n);
    }
}

[[cccc::comptime]] void cc_check_region(struct CcFn *f, Node *n) {
    if (NodeRegion(n, "checked") && !TokFromSystemMacro(TokenFromNode(n)))
        cc_region_node(f, n);
    // The casts a helper's arguments are given belong to the helper.
    if (cc_helper_call(n)) {
        for (int i = 0; i < CallArgCount(n); i++) {
            Node *argument = CallArgAt(n, i);
            while (NodeKind(argument) == NK_CAST)
                argument = NodeLhs(argument);
            cc_check_region(f, argument);
        }
        return;
    }
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        cc_check_region(f, kid[i]);
}

#endif // __CCCC_CHECKED_REGIONS_H
