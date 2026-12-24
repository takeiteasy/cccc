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

// Constant initializers of static storage, which are data that no function
// pass sees. Part of <cccc/checked.h>.

#ifndef __CCCC_CHECKED_STATICS_H
#define __CCCC_CHECKED_STATICS_H

#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <cccc/reflection.h>

// ---- Static initializers ---------------------------------------------------

// The variable being checked, and where in it the walk is.
struct CcStatic {
    Obj  *var;
    char  path[128]; // `g.d`, `table[].name`, for the error
    int   length;
    bool  checks; // bounds too, not only function types
    bool  unnamed; // the next value walked is an anonymous member
};

[[cccc::comptime]] void cc_path_add(struct CcStatic *s, const char *text) {
    while (*text && s->length < 127)
        s->path[s->length++] = *text++;
    s->path[s->length] = 0;
}

[[cccc::comptime]] bool cc_holds_checked(Type *type) {
    int kind = TypeKind(type);
    if (kind == TK_PTR) {
        struct CcDecl d = {type, 0};
        Type         *function = cc_function_type(type);
        return function ? cc_signature_ranged(function)
                        : cc_kind(d) != CCK_NONE;
    }
    if (kind == TK_ARRAY) {
        struct CcDecl d = {type, 0};
        return (cc_flags(d) & CCF_NT) || cc_holds_checked(TypeBase(type));
    }
    if (kind != TK_STRUCT)
        return false;
    for (int i = 0; i < StructMemberCount(type); i++) {
        Member *m = StructMemberAt(type, i);
        struct CcDecl d = {MemberType(m), m};
        if (cc_kind(d) != CCK_NONE || cc_holds_checked(MemberType(m)))
            return true;
    }
    return false;
}

// The member `name` of the struct at `*offset`, which moves to it.
[[cccc::comptime]] Member *cc_static_member(Type *type, const char *name,
                                            long *offset) {
    for (int i = 0; i < StructMemberCount(type); i++) {
        Member     *m     = StructMemberAt(type, i);
        const char *found = MemberName(m);
        long        at    = *offset + MemberOffset(m);
        if (found && !strcmp(found, name)) {
            *offset = at;
            return m;
        }
        if ((!found || !*found) && TypeKind(MemberType(m)) == TK_STRUCT) {
            Member *inner = cc_static_member(MemberType(m), name, &at);
            if (inner) {
                *offset = at;
                return inner;
            }
        }
    }
    return 0;
}

// Replaces the members `n` names with their values in the struct of `type` at
// `base`; false if one has none to read.
[[cccc::comptime]] bool cc_static_members(struct CcStatic *s, Node *n,
                                          Type *type, long base) {
    const char *name = NodeSiblingName(n);
    if (name) {
        long    offset = base;
        Member *m      = type ? cc_static_member(type, name, &offset) : 0;
        long    value  = 0;
        int     kind   = m ? TypeKind(MemberType(m)) : TK_VOID;
        // Only an integer can stand for itself as a literal.
        if (!m || MemberIsBitfield(m) || kind < TK_BOOL || kind > TK_LONG &&
            kind != TK_ENUM ||
            !VarInitInt(s->var, offset, TypeSize(MemberType(m)), &value))
            return false;
        int bits = TypeSize(MemberType(m)) * 8;
        if (TypeIsUnsigned(MemberType(m)) && bits < 64)
            value &= (1L << bits) - 1;
        ReplaceNode(n, MakeIntLiteral(value));
        return true;
    }
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        if (!cc_static_members(s, kid[i], type, base))
            return false;
    return true;
}

[[cccc::comptime]] bool cc_static_const(struct CcStatic *s, Node *arg,
                                        Type *type, long base, long *value) {
    Node *copy = CopyNode(arg);
    return cc_static_members(s, copy, type, base) && ConstIntValue(copy, value);
}

// The object and byte offset the pointer at `at` in the variable starts at.
[[cccc::comptime]] bool cc_static_stored(struct CcStatic *s, long at,
                                         Obj **object, long *offset) {
    *object = VarInitTarget(s->var, at);
    *offset = VarInitAddend(s->var, at);
    return *object != 0;
}

[[cccc::comptime]] bool cc_static_value(struct CcStatic *s, Node *n, Type *type,
                                        long base, Obj **object, long *offset);

// The same for the address of the lvalue `n`.
[[cccc::comptime]] bool cc_static_address(struct CcStatic *s, Node *n,
                                          Type *type, long base, Obj **object,
                                          long *offset) {
    const char *name = NodeSiblingName(n);
    if (name) {
        long at = base;
        if (!type || !cc_static_member(type, name, &at))
            return false;
        *object = s->var;
        *offset = at;
        return true;
    }
    int kind = NodeKind(n);
    if (kind == NK_VAR) {
        *object = NodeVarObj(n);
        *offset = 0;
        return true;
    }
    if (kind == NK_DEREF)
        return cc_static_value(s, NodeLhs(n), type, base, object, offset);
    if (kind == NK_MEMBER &&
        cc_static_address(s, NodeLhs(n), type, base, object, offset)) {
        *offset += MemberOffset(NodeMember(n));
        return true;
    }
    return false;
}

// The object and offset a constant pointer expression in a bounds argument
// points at. Names lead into the struct of `type` at `base`.
[[cccc::comptime]] bool cc_static_value(struct CcStatic *s, Node *n, Type *type,
                                        long base, Obj **object,
                                        long *offset) {
    int kind = NodeKind(n);
    if (kind == NK_CAST)
        return cc_static_value(s, NodeLhs(n), type, base, object, offset);
    if (kind == NK_ADDR)
        return cc_static_address(s, NodeLhs(n), type, base, object, offset);
    if (kind == NK_ADD || kind == NK_SUB) {
        long  by    = 0;
        Node *index = NodeRhs(n);
        // A subscript's offset comes converted to the pointer's type.
        while (NodeKind(index) == NK_CAST &&
               TypeKind(NodeType(index)) == TK_PTR)
            index = NodeLhs(index);
        if (!cc_static_value(s, NodeLhs(n), type, base, object, offset) ||
            !cc_static_const(s, index, type, base, &by))
            return false;
        *offset += kind == NK_ADD ? by : -by;
        return true;
    }
    // Untyped as they are, only the declarations tell which are arrays. A
    // dereference that is constant is a row.
    if (kind == NK_DEREF ||
        (kind == NK_VAR && TypeKind(ObjType(NodeVarObj(n))) == TK_ARRAY) ||
        (kind == NK_MEMBER &&
         TypeKind(MemberType(NodeMember(n))) == TK_ARRAY))
        return cc_static_address(s, n, type, base, object, offset);
    const char *name = NodeSiblingName(n);
    if (name) {
        long    at = base;
        Member *m  = type ? cc_static_member(type, name, &at) : 0;
        if (!m)
            return false;
        if (TypeKind(MemberType(m)) != TK_ARRAY)
            return cc_static_stored(s, at, object, offset);
        *object = s->var;
        *offset = at;
        return true;
    }
    // The variable may name itself.
    return kind == NK_VAR && NodeVarObj(n) == s->var &&
           cc_static_stored(s, 0, object, offset);
}

// Whether two Objs are one object, as a declaration in one input and its
// definition in another are.
[[cccc::comptime]] bool cc_static_same(Obj *a, Obj *b) {
    return a == b || ((!ObjIsDefinition(a) || !ObjIsDefinition(b)) &&
                      !strcmp(ObjName(a), ObjName(b)));
}

// The checked pointer at `at`, declared by `d`, a member of the struct of
// `type` at `base` or else no member.
[[cccc::comptime]] void cc_static_pointer(struct CcStatic *s, struct CcDecl d,
                                          Type *type, long base, long at) {
    Obj *target = 0;
    long start  = 0;
    if (!s->checks || !cc_ranged(d) ||
        !cc_static_stored(s, at, &target, &start))
        return;
    Type *to = ObjType(target);
    if (!cc_known_size(target, to) || !ObjIsDefinition(target))
        return;
    long        size = TypeSize(to), elem = TypeSize(TypeBase(d.type));
    const char *name = ObjName(target);
    if (name[0] == '.')
        name = "an unnamed object";
    long nt   = cc_kind(d) == CCK_NTARRAY ? elem : 0;
    long lo = start, hi = start, count = 0;
    if (cc_unknown(d))
        return;
    if (cc_has(d, "bounds")) {
        // Copies, as folding types them.
        Node *low  = CopyNode(cc_arg(d, "bounds", 0));
        Node *high = CopyNode(cc_arg(d, "bounds", 1));
        Obj  *from = 0, *until = 0;
        if (!cc_static_value(s, low, type, base, &from, &lo) ||
            !cc_static_value(s, high, type, base, &until, &hi) ||
            !cc_static_same(from, until))
            return;
        if (hi < lo)
            hi = lo;
        if (!cc_static_same(from, target)) {
            if (hi + nt > lo)
                MacroErrorAt(MakeIntLiteral(0),
                             "'%s': its bounds are not in what it points at",
                             s->path);
            return;
        }
    } else {
        long unit = elem;
        if (cc_has(d, "count")) {
            if (!cc_static_const(s, cc_arg(d, "count", 0), type, base, &count))
                return;
        } else if (cc_has(d, "byte_count")) {
            unit = 1;
            if (!cc_static_const(s, cc_arg(d, "byte_count", 0), type, base,
                                 &count))
                return;
        } else {
            count = cc_kind(d) == CCK_SINGLE;
        }
        if (count < 0)
            MacroErrorAt(MakeIntLiteral(0),
                         "'%s': checked-pointer bounds are not a valid range",
                         s->path);
        // More elements than the object has bytes cannot fit, and multiplying
        // could overflow.
        if (count > size)
            MacroErrorAt(MakeIntLiteral(0),
                         "'%s': checked-pointer bounds exceed the source's: "
                         "%ld %s of %s, which has %ld bytes",
                         s->path, count,
                         cc_has(d, "byte_count") ? "bytes" : "elements", name,
                         size);
        hi = start + count * unit;
    }
    long end = hi + nt;
    if (end <= lo || (lo >= 0 && end <= size))
        return;
    MacroErrorAt(MakeIntLiteral(0),
                 "'%s': checked-pointer bounds exceed the source's: bytes %ld "
                 "to %ld of %s, which has %ld",
                 s->path, lo, end, name, size);
}

// An initializer may not fill the slot an ntarray keeps for its terminator.
[[cccc::comptime]] void cc_static_fill(struct CcStatic *s, Type *type,
                                       int flags, long offset) {
    struct CcDecl d    = {type, 0, flags};
    Type         *elem = TypeBase(type);
    if (!s->checks || !(cc_flags(d) & CCF_NT) || cc_is_array(elem) ||
        TypeKind(elem) == TK_STRUCT)
        return;
    long size  = TypeSize(elem);
    long at    = offset + TypeSize(type) - size;
    long value = 0;
    if (size <= 0 || TypeSize(type) < size)
        return;
    if (VarInitTarget(s->var, at) ||
        (VarInitInt(s->var, at, size, &value) && value))
        MacroErrorAt(MakeIntLiteral(0),
                     "'%s': the initializer fills the terminator slot",
                     s->path);
}

// Walks the value of `type` at `offset`, a row with `flags` or an element of an
// array in the struct of `holder` at `base`. A union is left alone: the data
// does not say which member was set.
[[cccc::comptime]] void cc_static_walk(struct CcStatic *s, Type *type,
                                       long offset, int flags, Type *holder,
                                       long base) {
    bool unnamed = s->unnamed;
    s->unnamed   = false;
    if (!(flags & CCF_NT) && !cc_holds_checked(type))
        return;
    int length = s->length;
    if (TypeKind(type) == TK_PTR && cc_function_type(type)) {
        Obj *target = VarInitTarget(s->var, offset);
        if (target && ObjIsFunction(target) &&
            cc_signatures_differ(cc_function_type(type), ObjType(target)))
            MacroErrorAt(MakeIntLiteral(0),
                         "'%s': its function type declares different bounds "
                         "from %s",
                         s->path, ObjName(target));
    } else if (TypeKind(type) == TK_PTR) {
        struct CcDecl d = {type, 0};
        cc_static_pointer(s, d, holder, base, offset);
    } else if (TypeKind(type) == TK_ARRAY) {
        struct CcDecl d    = {type, 0, flags};
        Type         *elem = TypeBase(type);
        cc_static_fill(s, type, flags, offset);
        cc_path_add(s, "[]");
        int kind = TypeKind(elem);
        if (kind != TK_PTR && kind != TK_ARRAY && kind != TK_STRUCT) {
            s->length       = length;
            s->path[length] = 0;
            return;
        }
        for (long i = 0; i < TypeArrayLen(type); i++)
            cc_static_walk(s, elem, offset + i * TypeSize(elem), cc_flags(d),
                           holder, base);
    } else if (TypeKind(type) == TK_STRUCT || TypeKind(type) == TK_UNION) {
        // The members of an anonymous one are its holder's.
        if (!unnamed) {
            holder = type;
            base   = offset;
        }
        for (int i = 0; TypeKind(type) == TK_STRUCT &&
                        i < StructMemberCount(type);
             i++) {
            Member     *m    = StructMemberAt(type, i);
            const char *name = MemberName(m);
            long        at   = offset + MemberOffset(m);
            s->length        = length;
            if (name && *name) {
                cc_path_add(s, ".");
                cc_path_add(s, name);
            }
            struct CcDecl d = {MemberType(m), m};
            if (TypeKind(MemberType(m)) == TK_PTR && cc_kind(d) != CCK_NONE) {
                cc_static_pointer(s, d, holder, base, at);
            } else {
                s->unnamed = !name || !*name;
                cc_static_walk(s, MemberType(m), at,
                               cc_is_array(MemberType(m)) ? cc_flags(d) : 0,
                               holder, base);
            }
        }
    }
    s->length  = length;
    s->path[length] = 0;
}

[[cccc::comptime]] void __cccc_checked_statics(Obj *var) {
    const char *option = PluginOption("checked");
    if (!strncmp(ObjName(var), "__cccc_", 7))
        return;
    if (ObjRegion(var, "checked"))
        cc_region_initializer(var);
    struct CcStatic s = {var};
    s.checks = !option || strcmp(option, "off");
    s.path[0] = 0;
    s.length  = 0;
    // A static local and a literal have names of the compiler's own.
    cc_path_add(&s, ObjName(var)[0] == '.' ? "initializer" : ObjName(var));
    cc_static_walk(&s, ObjType(var), 0, 0, 0, 0);
}

#endif // __CCCC_CHECKED_STATICS_H
