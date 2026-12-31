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

// Checked pointer attributes and dynamic_check. Part of <cccc/checked.h>.

#ifndef __CCCC_CHECKED_DECLARE_H
#define __CCCC_CHECKED_DECLARE_H

#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <cccc/reflection.h>

// Declares `count` and `kid`, the children of `n`, on the caller's stack.
#define CC_CHILDREN(n, count, kid)                                             \
    int    count = NodeChildCount(n);                                          \
    Node **kid   = __builtin_alloca(count * sizeof *kid);                      \
    if (count)                                                                 \
    NodeChildren(n, kid, count)

#define CCF_ARRAY 1 // a checked array
#define CCF_NT    2 // with a terminator

#define CCK_NONE    0
#define CCK_SINGLE  1
#define CCK_ARRAY   2
#define CCK_NTARRAY 3

// Where a declaration's attributes are: on a type, or on a struct member.
struct CcDecl {
    Type   *type; // the declared pointer or array type
    Member *member;
    int     inherit; // CCF_* of the arrays a row is in
    Type   *sized;   // a variable's own type, with the lengths it ran with
};

// What a value's range can come from.
#define CCR_ACCESS 1 // a checked pointer: accesses are checked
#define CCR_EXTENT 2 // an object of known size: checked when it moves on
#define CCR_SUB    4 // a row or member, which libc may go beyond
#define CCR_ALLOC  8 // what an allocator returned
#define CCR_NTROWS 16 // rows of an ntarray, for a pointer to arrays
#define CCR_STRING 32 // an ntarray with no bounds: scanned as it is read
#define CCR_MAYBE 64 // what an allocator returned, if the call reached one

// A plain local that takes its range from what is assigned to it, held in
// locals of its own. Accesses stop at `hi`, and a read may go on to `end`, past
// an ntarray's terminator. [alo, ahi) is the object it last pointed into.
struct CcCarry {
    Obj  *var;
    Node *lo, *hi, *end, *alo, *ahi;
    Node *wlo, *whi; // the whole object, where [alo, ahi) is part of one
    Node *slot;      // the size of the terminator each row ends in, or 0
    Node *sbase;     // where an unbounded string it holds starts
    Node *selem;     // and its element size, or 0
    bool  out;       // cannot be followed
    int   from; // CCR_* of the ranges it is given
    bool  nt;   // one may end at a terminator
};

// The range of one value: the carried one, the object's, or both.
struct CcRange {
    Node *lo, *hi, *end, *alo, *ahi, *wlo, *whi;
};

// An unbounded string whose scan is remembered, in `CcFn.scans[index]`.
struct CcSeen {
    Node *slot;   // the pointer to it
    int   index;  // the shared ones come last
    bool  shared; // other functions can change the pointer or reach the string
};

// An unbounded string as the source of a comparison.
struct CcString {
    Node *start;       // where it starts, or NULL for the value itself
    Node *size;        // its element size, 0 if the value is in none
    Node *scan;        // where its scan is kept, as a helper takes it
    Node *lo, *hi, *end; // the range to fill in
};

// A checked pointer and, in locals, the range [lo, hi), readable to `end`, of
// what it was last given. Accesses stay inside it when its bounds grow
// afterwards. One that only this function can change always has that range. A
// shared one has it while it holds `value` and `calls` is still `when`.
struct CcKept {
    Node *slot; // the pointer
    Node *lo, *hi, *end;
    Node *value, *when;
    Node *at;     // its address
    Node *object; // that of the struct whose members its bounds name, or NULL
    Node *due;    // whether to compare at return, or NULL for never
    struct CcDecl d;
    bool  shared;
    bool  wanted;   // something can use the range
    bool  outlives; // is there after the function returns
    bool  late;     // its bounds are written after the last check
};

// How many things that can affect a run it is filed under.
#define CC_KEYS 12

// A pointer stored into a checked variable or member. Its check runs after
// `anchor`, the last of the writes to the names its bounds use.
struct CcRun {
    Node       *store, *anchor, *check;
    Node       *lo, *hi, *end; // the range of what was stored
    bool        open;
    int         next; // the next run with this anchor, counting from 1
    // While open: what a write must touch to concern it, the names in its
    // bounds first, and the next run filed under each.
    const void *key[CC_KEYS];
    int         link[CC_KEYS];
    int         nkey, named;
    bool        wide; // more than fit, so every write looks at it
    bool        alloc; // what was stored came from an allocator
    Obj        *owner; // whose parameters the bounds name by position
    struct CcDecl d;      // what was stored into
    Node         *object; // the struct around the array that was
};

// An open-addressed table from a pointer to a non-zero int. A key may be given
// more than one value.
struct CcMap {
    const void **key;
    int         *value;
    int          mask;
};

// Gives `map` room for `entries` values, on the caller's stack.
#define CC_MAP(map, entries)                                                   \
    do {                                                                       \
        int cc_size = 4;                                                       \
        while (cc_size < 2 * (entries))                                        \
            cc_size *= 2;                                                      \
        (map).mask  = cc_size - 1;                                             \
        (map).key   = __builtin_alloca(cc_size * sizeof *(map).key);           \
        (map).value = __builtin_alloca(cc_size * sizeof *(map).value);         \
        cc_map_clear(&(map));                                                  \
    } while (0)

[[cccc::comptime]] void cc_map_clear(struct CcMap *map) {
    for (int i = 0; i <= map->mask; i++)
        map->key[i] = 0;
}

[[cccc::comptime]] int cc_map_slot(struct CcMap *map, const void *key) {
    unsigned long bits = (unsigned long)key;
    return (int)((bits ^ (bits >> 4) ^ (bits >> 13)) & map->mask);
}

// The slot of the next value `key` was given, from `at` on, or -1. Start with
// `at` as cc_map_slot gives it.
[[cccc::comptime]] int cc_map_find(struct CcMap *map, const void *key, int at) {
    for (; map->key[at]; at = (at + 1) & map->mask)
        if (map->key[at] == key)
            return at;
    return -1;
}

// The value of a key given only one, or 0.
[[cccc::comptime]] int cc_map_get(struct CcMap *map, const void *key) {
    if (!map->key)
        return 0;
    int at = cc_map_find(map, key, cc_map_slot(map, key));
    return at < 0 ? 0 : map->value[at];
}

[[cccc::comptime]] void cc_map_add(struct CcMap *map, const void *key,
                                   int value) {
    int at = cc_map_slot(map, key);
    while (map->key[at])
        at = (at + 1) & map->mask;
    map->key[at]   = key;
    map->value[at] = value;
}

// The value of a key given only one, adding it as 0.
[[cccc::comptime]] int *cc_map_at(struct CcMap *map, const void *key) {
    int at = cc_map_find(map, key, cc_map_slot(map, key));
    if (at < 0) {
        cc_map_add(map, key, 0);
        at = cc_map_find(map, key, cc_map_slot(map, key));
    }
    return &map->value[at];
}

// How many functions <cccc/checked/libc.h> has bounds for.
#define CC_LIBC_ROWS 34
#define CC_ALLOCATORS 4

struct CcFn {
    Obj            *fn;
    struct CcCarry *carry;
    int             ncarry;
    bool            checks;
    bool            narrow;     // the call may write data over a terminator
    struct CcRun   *run;
    int             nrun;
    struct CcMap    bystore, byanchor; // runs, counting from 1
    int            *live, nlive;       // the runs opened since all were closed
    struct CcMap    watch;             // open runs by key
    int            *wide, nwide;
    struct CcMap    carried, held_slot, taken_slot, scanned, locals, chosen;
    struct CcMap    seen_at; // strings' scans by the expression naming them
    struct CcMap    slot_at; // kept pointers by the same, counting from 1
    Obj           **local; // the user's locals, in order
    int             nlocal;
    Node          **step; // what goes ahead of the body
    int             nstep;
    struct CcKept  *kept;
    int             nkept, nshared;
    struct CcMap    named;  // shared pointers by the names in their bounds
    struct CcMap    joined; // the runs whose check waits for a write
    int             joins;  // how many more it has room for
    struct CcMap    late;   // the shared pointers another write may outgrow
    int             nlate;
    Node           *calls;  // counts the calls that may resize what is kept
    bool            has_asm;
    Node          **taken; // whose address is taken, or that `asm` names
    int             ntaken;
    struct CcSeen  *seen;
    int             nseen, nseen_shared;
    Node           *scans;     // an array of struct __cccc_scan, or NULL
    int             elems;     // the sizes its strings' elements have, as bits
    bool            making;    // an initialiser is being walked
    Node          **saved;     // parameters as at entry, for return bounds
    // The conditions already given a local, and those locals, which FnLocalAt
    // does not list.
    Obj           **held;
    int             njoined;
    Obj            *alias;     // the temporary an update writes through,
    Node           *alias_of;  // and what it points at
    Node           *under;     // the row an access being walked goes through
    Obj            *literal;   // the last array literal a region reported
    // The libc table's rows, and the functions they are for, once looked up.
    Obj            *libc_row[CC_LIBC_ROWS], *libc_fn[CC_LIBC_ROWS];
    bool            libc_known[CC_LIBC_ROWS];
    Obj            *allocator[CC_ALLOCATORS]; // the same for these
    bool            allocator_known[CC_ALLOCATORS];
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

[[cccc::comptime]] bool cc_is_array(Type *type);
[[cccc::comptime]] int  cc_flags(struct CcDecl d);

[[cccc::comptime]] int cc_kind(struct CcDecl d) {
    if (d.type && cc_is_array(d.type)) {
        int flags = cc_flags(d);
        if (!flags)
            return CCK_NONE;
        // The rows of an array are all there, with no terminator among them.
        return (flags & CCF_NT) && !cc_is_array(TypeBase(d.type))
                   ? CCK_NTARRAY
                   : CCK_ARRAY;
    }
    if (!d.type || TypeKind(d.type) != TK_PTR)
        return CCK_NONE;
    // The rows a parameter points at have their own.
    if (cc_has(d, "ntarray"))
        return cc_is_array(TypeBase(d.type)) && ParamArrayBound(d.type)
                   ? CCK_ARRAY
                   : CCK_NTARRAY;
    if (cc_has(d, "array"))
        return CCK_ARRAY;
    return cc_has(d, "single") ? CCK_SINGLE : CCK_NONE;
}

// `@bounds(unknown)`: a checked pointer with no range to check.
[[cccc::comptime]] bool cc_unknown(struct CcDecl d) {
    if (!cc_has(d, "bounds"))
        return false;
    const char *word = StringLiteralValue(cc_arg(d, "bounds", 0));
    return word && !strcmp(word, "unknown");
}

// ---- Declaration checks ----------------------------------------------------

[[cccc::comptime]] bool cc_has_effects(Node *n) {
    int kind = NodeKind(n);
    if (kind == NK_ASSIGN || kind == NK_FUNCALL || kind == NK_STMT_EXPR ||
        kind == NK_CAS || kind == NK_EXCH || kind == NK_ASTORE ||
        kind == NK_BLOCK_CALL || kind == NK_OVERFLOW_ARITH || kind == NK_ASM)
        return true;
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        if (cc_has_effects(kid[i]))
            return true;
    return false;
}

[[cccc::comptime]] bool cc_is_call(Node *n) {
    return NodeKind(n) == NK_FUNCALL || NodeKind(n) == NK_BLOCK_CALL;
}

// Whether `n` calls the function `name` directly.
[[cccc::comptime]] bool cc_calls(Node *n, const char *name) {
    return NodeKind(n) == NK_FUNCALL && NodeKind(NodeLhs(n)) == NK_VAR &&
           !strcmp(ObjName(NodeVarObj(NodeLhs(n))), name);
}

[[cccc::comptime]] struct CcDecl cc_target(AttrTarget *target) {
    struct CcDecl d = {AttrTargetType(target), AttrTargetMember(target)};
    // The pointers in an array member, and the arrays a member points at, carry
    // attributes of their own.
    if (d.member && d.type && d.type != MemberType(d.member))
        d.member = 0;
    if (AttrTargetKind(target) == ATTR_TARGET_FUNCTION)
        MacroErrorAt(0, "'%s': write a return value's checked attribute after "
                        "the '*'",
                     __cccc_target_name(target));
    if (!d.type || (TypeKind(d.type) != TK_PTR && !cc_is_array(d.type)))
        MacroErrorAt(0, "'%s': a checked attribute needs a pointer or an array",
                     __cccc_target_name(target));
    return d;
}

// The library's own declarations need no validating: their bounds may call
// functions, which a program's may not.
[[cccc::comptime]] bool cc_own(AttrTarget *target) {
    const char *name = AttrTargetName(target); // NULL: an unnamed parameter
    return name && !strncmp(name, "__cccc_", 7);
}

[[cccc::comptime]] void cc_check_kind(AttrTarget *target) {
    if (cc_own(target))
        return;
    struct CcDecl d = cc_target(target);
    if (cc_has(d, "single") + cc_has(d, "array") + cc_has(d, "ntarray") > 1)
        MacroErrorAt(0, "'%s': a pointer has one checked kind",
                     __cccc_target_name(target));
    Type *elem = TypeBase(d.type);
    if (cc_is_array(d.type)) {
        if (cc_has(d, "single"))
            MacroErrorAt(0, "'%s': [[cccc::single]] needs a pointer",
                         __cccc_target_name(target));
        if (cc_has(d, "ntarray") && TypeKind(d.type) == TK_ARRAY &&
            !TypeArrayLen(d.type) && !d.member)
            MacroErrorAt(0, "'%s': an ntarray needs room for its terminator",
                         __cccc_target_name(target));
        if (d.member && TypeKind(d.type) == TK_ARRAY &&
            TypeArrayLen(d.type) <= 0 && !cc_has(d, "count") &&
            !cc_has(d, "byte_count") && !cc_has(d, "bounds"))
            MacroErrorAt(0, "'%s': a checked flexible array member needs "
                            "bounds",
                         __cccc_target_name(target));
        while (cc_is_array(elem))
            elem = TypeBase(elem);
    } else if (!d.member && ParamArrayBound(d.type) &&
               cc_has_effects(ParamArrayBound(d.type))) {
        MacroErrorAt(0, "'%s': an array length cannot have side effects",
                     __cccc_target_name(target));
    }
    if (!cc_is_array(d.type) && !d.member && ParamArrayBound(d.type))
        while (cc_is_array(elem))
            elem = TypeBase(elem);
    int base = TypeKind(elem);
    if (cc_has(d, "ntarray") && (base == TK_STRUCT || base == TK_UNION ||
                                 base == TK_ARRAY || base == TK_VLA))
        MacroErrorAt(0, "'%s': an ntarray's elements must be scalars",
                     __cccc_target_name(target));
}

[[cccc::comptime]] void cc_check_bounds_attr(AttrTarget *target, Node *a,
                                             Node *b) {
    if (cc_own(target))
        return;
    struct CcDecl d = cc_target(target);
    if (!cc_has(d, "array") && !cc_has(d, "ntarray"))
        MacroErrorAt(0, "'%s': bounds need [[cccc::array]] or "
                        "[[cccc::ntarray]]",
                     __cccc_target_name(target));
    if (cc_is_array(d.type) &&
        (TypeKind(d.type) == TK_VLA || TypeArrayLen(d.type) > 0))
        MacroErrorAt(0, "'%s': an array is bounded by its length; bounds on "
                        "a pointer to arrays follow its '*'",
                     __cccc_target_name(target));
    if (cc_has(d, "count") + cc_has(d, "byte_count") + cc_has(d, "bounds") > 1)
        MacroErrorAt(0, "'%s': a pointer has one bounds expression",
                     __cccc_target_name(target));
    if (cc_has_effects(a) || (b && cc_has_effects(b)))
        MacroErrorAt(0, "'%s': a bounds expression cannot have side effects",
                     __cccc_target_name(target));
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

[[cccc::comptime(attribute("bounds"), words("unknown"))]] void
__cccc_attr_bounds(AttrTarget *target, Node *lo, ...) {
    if (cc_own(target))
        return;
    struct CcDecl d     = cc_target(target);
    int           count = d.member ? MemberAttrArgCount(d.member, "bounds")
                                   : ParamAttrArgCount(d.type, "bounds");
    if (count != (cc_unknown(d) ? 1 : 2))
        MacroErrorAt(0, "'%s': write bounds(lo, hi) or bounds(unknown)",
                     __cccc_target_name(target));
    cc_check_bounds_attr(target, lo, count == 2 ? cc_arg(d, "bounds", 1) : 0);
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

#endif // __CCCC_CHECKED_DECLARE_H
