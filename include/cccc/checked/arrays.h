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

// Checked arrays: their kinds, constant indices and terminator slots. Part of
// <cccc/checked.h>.

#ifndef __CCCC_CHECKED_ARRAYS_H
#define __CCCC_CHECKED_ARRAYS_H

#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <cccc/reflection.h>

#define CCF_ARRAY 1
#define CCF_NT    2

[[cccc::comptime]] bool cc_is_array(Type *type) {
    int kind = TypeKind(type);
    return kind == TK_ARRAY || kind == TK_VLA;
}

// What makes an array checked: its own attributes, and those of the arrays
// it is a row of.
[[cccc::comptime]] int cc_flags(struct CcDecl d) {
    int flags = d.inherit;
    if (cc_has(d, "array"))
        flags |= CCF_ARRAY;
    if (cc_has(d, "ntarray"))
        flags |= CCF_ARRAY | CCF_NT;
    return flags;
}

// The length a parameter's `[]` gave, if it bounds the pointer.
[[cccc::comptime]] Node *cc_param_bound(struct CcDecl d) {
    if (d.member || TypeKind(d.type) != TK_PTR)
        return 0;
    return ParamArrayBound(d.type);
}

// Whether `d` declares a checked array, decayed or not.
[[cccc::comptime]] bool cc_array_decl(struct CcDecl d) {
    if (!d.type)
        return false;
    if (cc_is_array(d.type))
        return cc_flags(d) != 0;
    return cc_param_bound(d) && (cc_has(d, "array") || cc_has(d, "ntarray"));
}

[[cccc::comptime]] Node *cc_uncast(Node *n) {
    while (NodeKind(n) == NK_CAST)
        n = NodeLhs(n);
    return n;
}

[[cccc::comptime]] bool cc_constant(Node *n, long *value) {
    n        = cc_uncast(n);
    int kind = NodeKind(n);
    if (kind == NK_NUM) {
        *value = NodeIntValue(n);
        return true;
    }
    long left = 0, right = 0;
    if (kind != NK_MUL || !cc_constant(NodeLhs(n), &left) ||
        !cc_constant(NodeRhs(n), &right))
        return false;
    *value = left * right;
    return true;
}

// Whether the byte `offset` of `type` is in the terminator slot of an ntarray
// in it. Only the innermost row of an array has one.
[[cccc::comptime]] bool cc_terminator_at(Type *type, int flags, long offset) {
    if (TypeKind(type) == TK_ARRAY) {
        struct CcDecl d     = {type, 0, flags};
        Type         *elem  = TypeBase(type);
        long          size  = TypeSize(elem);
        flags               = cc_flags(d);
        if (size <= 0)
            return false;
        if (cc_is_array(elem) || TypeKind(elem) == TK_STRUCT)
            return cc_terminator_at(elem, flags, offset % size);
        return (flags & CCF_NT) && offset >= TypeSize(type) - size;
    }
    if (TypeKind(type) != TK_STRUCT)
        return false;
    for (int i = 0; i < StructMemberCount(type); i++) {
        Member *m    = StructMemberAt(type, i);
        long    at   = offset - MemberOffset(m);
        Type   *held = MemberType(m);
        if (at < 0 || at >= TypeSize(held))
            continue;
        struct CcDecl d = {held, m};
        return cc_terminator_at(held, cc_is_array(held) ? cc_flags(d) : 0, at);
    }
    return false;
}

// Where in a variable the constant subscripts of `address` lead, or false.
[[cccc::comptime]] bool cc_constant_place(Node *address, Obj **var,
                                          long *offset) {
    Node *n  = cc_uncast(address);
    long  by = 0;
    if (NodeKind(n) == NK_ADD && cc_constant(NodeRhs(n), &by)) {
        *offset += by;
        n = cc_uncast(NodeLhs(n));
    }
    if (NodeKind(n) == NK_ADDR)
        n = NodeLhs(n);
    if (NodeKind(n) == NK_DEREF)
        return cc_constant_place(NodeLhs(n), var, offset);
    if (NodeKind(n) == NK_MEMBER) {
        *offset += MemberOffset(NodeMember(n));
        return cc_constant_place(NodeLhs(n), var, offset);
    }
    if (NodeKind(n) != NK_VAR)
        return false;
    *var = NodeVarObj(n);
    return true;
}

// A string or list may not fill the slot kept for the terminator. Initializers
// are stores after the zeroing of what they fill.
[[cccc::comptime]] void cc_check_fill(Obj *var, Node *n) {
    if (NodeKind(n) == NK_COMMA) {
        cc_check_fill(var, NodeLhs(n));
        cc_check_fill(var, NodeRhs(n));
        return;
    }
    if (NodeKind(n) != NK_ASSIGN)
        return;
    Node *to = NodeLhs(n);
    if (NodeKind(to) != NK_DEREF && NodeKind(to) != NK_MEMBER)
        return;
    Obj *into   = 0;
    long offset = 0, value = 0;
    if (!cc_constant_place(to, &into, &offset) ||
        into != var || !cc_constant(NodeRhs(n), &value) || !value)
        return;
    if (cc_terminator_at(ObjType(var), 0, offset))
        MacroErrorAt(NodeLhs(n),
                     "'%s': the initializer fills the terminator slot",
                     ObjName(var));
}

[[cccc::comptime]] void cc_check_fills(Node *n) {
    int count = NodeChildCount(n);
    for (int i = 0; i < count; i++)
        cc_check_fills(NodeChildAt(n, i));
    if (NodeKind(n) == NK_COMMA && NodeKind(NodeLhs(n)) == NK_MEMZERO)
        cc_check_fill(NodeVarObj(NodeLhs(n)), NodeRhs(n));
}

#endif // __CCCC_CHECKED_ARRAYS_H
