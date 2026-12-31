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

// The range a checked pointer was last given, which it is held to when its bounds
// grow afterwards. Part of <cccc/checked.h>.

#ifndef __CCCC_CHECKED_KEPT_H
#define __CCCC_CHECKED_KEPT_H

#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <cccc/reflection.h>

// ---- Kept ranges -----------------------------------------------------------

// The same for expressions cc_same holds to be one.
[[cccc::comptime]] unsigned long cc_mix(Node *n) {
    int           kind = NodeKind(n);
    unsigned long hash = kind * 31UL;
    if (kind == NK_VAR)
        hash += (unsigned long)NodeVarObj(n);
    if (kind == NK_MEMBER)
        hash += (unsigned long)NodeMember(n);
    if (kind == NK_NUM)
        hash += NodeIntValue(n);
    CC_CHILDREN(n, count, kid);
    if (kind == NK_DEREF)
        kid[0] = cc_bare(kid[0]);
    for (int i = 0; i < count; i++)
        hash = hash * 1000003UL ^ cc_mix(kid[i]);
    return hash;
}

[[cccc::comptime]] const void *cc_key(Node *n) {
    return (const void *)(cc_mix(n) | 1);
}

// A slot seen and refused has an entry with no locals.
[[cccc::comptime]] struct CcKept *cc_slot_of(struct CcFn *f, Node *slot) {
    if (!f->held_slot.key)
        return 0;
    int filed = cc_map_get(&f->slot_at, slot);
    if (filed)
        return &f->kept[filed - 1];
    const void *key = cc_key(slot);
    for (int at = cc_map_slot(&f->held_slot, key);
         (at = cc_map_find(&f->held_slot, key, at)) >= 0;
         at = (at + 1) & f->held_slot.mask) {
        struct CcKept *kept = &f->kept[f->held_slot.value[at] - 1];
        if (cc_same(kept->slot, slot))
            return kept;
    }
    return 0;
}

[[cccc::comptime]] struct CcKept *cc_kept_of(struct CcFn *f, Node *slot) {
    struct CcKept *kept = cc_slot_of(f, slot);
    return kept && kept->lo ? kept : 0;
}

// Whether `outer` is `slot`, or a struct it is a member of.
[[cccc::comptime]] bool cc_holds(Node *outer, Node *slot) {
    for (;;) {
        if (cc_same(outer, slot))
            return true;
        if (NodeKind(slot) != NK_MEMBER)
            return false;
        slot = NodeLhs(slot);
    }
}

[[cccc::comptime]] bool cc_taken_itself(struct CcFn *f, Node *slot) {
    const void *key = cc_key(slot);
    for (int at = cc_map_slot(&f->taken_slot, key);
         (at = cc_map_find(&f->taken_slot, key, at)) >= 0;
         at = (at + 1) & f->taken_slot.mask)
        if (cc_same(f->taken[f->taken_slot.value[at] - 1], slot))
            return true;
    return false;
}

// Collects what may change unseen: whose address is taken, or `asm` names.
[[cccc::comptime]] void cc_find_taken(struct CcFn *f, Node *n, bool in_asm) {
    int  kind  = NodeKind(n);
    bool taken = kind == NK_ADDR && !NodeIsRmwAddress(n);
    if (kind == NK_ASM)
        f->has_asm = true;
    if (taken || (in_asm && kind == NK_VAR)) {
        if (f->taken) {
            Node *slot = taken ? NodeLhs(n) : n;
            if (!cc_taken_itself(f, slot)) {
                f->taken[f->ntaken++] = slot;
                cc_map_add(&f->taken_slot, cc_key(slot), f->ntaken);
            }
        } else {
            f->ntaken++;
        }
    }
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        cc_find_taken(f, kid[i], in_asm || kind == NK_ASM);
}

[[cccc::comptime]] bool cc_taken(struct CcFn *f, Node *slot) {
    for (;;) {
        if (cc_taken_itself(f, slot))
            return true;
        if (NodeKind(slot) != NK_MEMBER)
            return false;
        slot = NodeLhs(slot);
    }
}

// Whether `slot` is a local or parameter, or a member of a local struct, that
// only this function changes.
[[cccc::comptime]] bool cc_private(struct CcFn *f, Node *slot) {
    Node *at = slot;
    while (NodeKind(at) == NK_MEMBER) {
        at = NodeLhs(at);
        if (TypeKind(NodeType(at)) != TK_STRUCT)
            return false;
    }
    if (NodeKind(at) != NK_VAR)
        return false;
    Obj *var = NodeVarObj(at);
    int  unused;
    return (cc_is_local(f, var) ||
            cc_param_owner(f->fn, var, &unused)) &&
           !ObjIsStatic(var) && !ObjIsCaptured(var) &&
           !TypeIsVolatile(ObjType(var)) && !TypeIsVolatile(NodeType(slot)) &&
           !TypeIsAtomic(NodeType(slot)) && !cc_taken(f, slot);
}

// ---- Pointers others can change --------------------------------------------

// What a kept pointer is part of: a variable, or what a pointer leads to.
[[cccc::comptime]] Node *cc_slot_base(Node *slot) {
    while (NodeKind(slot) == NK_MEMBER)
        slot = NodeLhs(slot);
    return slot;
}

// Whether a pointer that is not private can be recognised when it is read
// again: a variable, or a member of a struct.
[[cccc::comptime]] bool cc_shared(struct CcFn *f, Node *slot) {
    if (f->has_asm || TypeIsVolatile(NodeType(slot)) ||
        TypeIsAtomic(NodeType(slot)) || cc_has_effects(slot))
        return false;
    for (Node *at = slot; NodeKind(at) == NK_MEMBER; at = NodeLhs(at))
        if (TypeKind(NodeType(NodeLhs(at))) != TK_STRUCT)
            return false;
    Node *base = cc_slot_base(slot);
    if (TypeIsVolatile(NodeType(base)))
        return false;
    return NodeKind(base) == NK_DEREF ||
           (NodeKind(base) == NK_VAR && !ObjIsCaptured(NodeVarObj(base)));
}

[[cccc::comptime]] bool cc_names_local(struct CcFn *f, Node *n) {
    int unused;
    if (NodeKind(n) == NK_VAR &&
        (cc_is_local(f, NodeVarObj(n)) ||
         cc_param_owner(f->fn, NodeVarObj(n), &unused)))
        return true;
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        if (cc_names_local(f, kid[i]))
            return true;
    return false;
}

// Whether the pointer and its bounds are still there after the function.
[[cccc::comptime]] bool cc_outlives(struct CcFn *f, struct CcKept *kept) {
    Node *base = cc_slot_base(kept->slot);
    int   unused;
    if (NodeKind(base) == NK_VAR && !ObjIsStatic(NodeVarObj(base)) &&
        (cc_is_local(f, NodeVarObj(base)) ||
         cc_param_owner(f->fn, NodeVarObj(base), &unused)))
        return false;
    const char *names[2] = {"count", "byte_count"};
    for (int i = 0; i < 2; i++)
        if (cc_has(kept->d, names[i]) &&
            cc_names_local(f, cc_arg(kept->d, names[i], 0)))
            return false;
    for (int i = 0; i < 2 && cc_has(kept->d, "bounds"); i++)
        if (cc_names_local(f, cc_arg(kept->d, "bounds", i)))
            return false;
    return true;
}

// The pointers that are stored into and whose bounds name something. Those that
// are not private have no locals until a late write calls for them.
[[cccc::comptime]] void cc_find_kept(struct CcFn *f, Node *n) {
    Node *lvalue = NodeKind(n) == NK_ASSIGN && !cc_steps(n) ? NodeLhs(n) : 0;
    if (lvalue && (NodeKind(lvalue) == NK_VAR ||
                   NodeKind(lvalue) == NK_MEMBER) &&
        !cc_slot_of(f, lvalue)) {
        struct CcRun run = {n};
        int          unused;
        run.d = cc_stored(f, lvalue);
        if (NodeKind(lvalue) == NK_VAR)
            run.owner = cc_param_owner(f->fn, NodeVarObj(lvalue), &unused);
        if (run.d.type && cc_run_names(&run, 0, 0)) {
            struct CcKept kept = {CopyNode(lvalue)};
            kept.d             = run.d;
            if (cc_private(f, lvalue)) {
                Type *type = MakePointer(GetType("char"));
                kept.lo    = MakeLocalVarUnique(type);
                kept.hi    = MakeLocalVarUnique(type);
                kept.end   = MakeLocalVarUnique(type);
            } else if (cc_shared(f, lvalue)) {
                kept.shared = true;
                f->nshared++;
            }
            f->kept[f->nkept++] = kept;
            cc_map_add(&f->held_slot, cc_key(lvalue), f->nkept);
        }
    }
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        cc_find_kept(f, kid[i]);
}

// Counts the expressions that name a kept pointer, or files them once there is
// room. They are found again by node, as the checks rewrite what leads to them.
[[cccc::comptime]] int cc_file_slots(struct CcFn *f, Node *n) {
    int kind = NodeKind(n), found = 0;
    if ((kind == NK_VAR || kind == NK_MEMBER) &&
        TypeKind(NodeType(n)) == TK_PTR) {
        struct CcKept *kept = cc_slot_of(f, n);
        if (kept && f->slot_at.key && !cc_map_get(&f->slot_at, n))
            cc_map_add(&f->slot_at, n, kept - f->kept + 1);
        found = kept != 0;
    }
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        found += cc_file_slots(f, kid[i]);
    return found;
}

[[cccc::comptime]] const void *cc_name_in(Node *object, const void *name) {
    return (const void *)(((unsigned long)name * 31UL ^ cc_mix(object)) | 1);
}

// Files `kept` under the names its bounds use, members with their struct.
[[cccc::comptime]] void cc_file_names(struct CcFn *f, struct CcKept *kept,
                                      int index) {
    struct CcRun run = {0};
    run.d            = kept->d;
    cc_watch_names(&run);
    if (run.wide)
        kept->shared = false; // names too much to follow
    for (int i = 0; kept->shared && i < run.nkey; i++) {
        cc_map_add(&f->named, run.key[i], index);
        if (NodeKind(kept->slot) == NK_MEMBER)
            cc_map_add(&f->named,
                       cc_name_in(cc_enclosing(NodeLhs(kept->slot)),
                                  run.key[i]),
                       index);
    }
}

// Whether the check of a store into `kept` waits for `write`.
[[cccc::comptime]] bool cc_awaited(struct CcFn *f, struct CcKept *kept,
                                   Node *write) {
    for (int at = cc_map_slot(&f->joined, write);
         (at = cc_map_find(&f->joined, write, at)) >= 0;
         at = (at + 1) & f->joined.mask)
        if (cc_same(NodeLhs(f->run[f->joined.value[at] - 1].store),
                    kept->slot))
            return true;
    return false;
}

[[cccc::comptime]] void cc_late_keyed(struct CcFn *f, const void *key,
                                      Node *write) {
    for (int at = cc_map_slot(&f->named, key);
         (at = cc_map_find(&f->named, key, at)) >= 0;
         at = (at + 1) & f->named.mask) {
        struct CcKept *kept = &f->kept[f->named.value[at] - 1];
        if (cc_awaited(f, kept, write))
            continue;
        kept->wanted = true;
        if (!kept->outlives)
            continue;
        if (f->late.key)
            cc_map_add(&f->late, write, f->named.value[at]);
        f->nlate++;
    }
}

// Notes the temporary an update is about to write through, if `assign` sets it.
[[cccc::comptime]] bool cc_note_alias(struct CcFn *f, Node *assign) {
    Node *value = cc_uncast(NodeRhs(assign)), *lvalue = NodeLhs(assign);
    if (NodeKind(value) != NK_ADDR || !NodeIsRmwAddress(value) ||
        NodeKind(lvalue) != NK_VAR)
        return false;
    f->alias    = NodeVarObj(lvalue);
    f->alias_of = NodeLhs(value);
    return true;
}

// The writes to a name in the bounds of a shared pointer that no store's check
// waits for.
[[cccc::comptime]] void cc_find_late(struct CcFn *f, Node *n) {
    if (cc_is_init(n))
        return;
    if (NodeKind(n) == NK_ASSIGN) {
        if (!cc_note_alias(f, n)) {
            Node *lvalue = cc_unalias(f, NodeLhs(n));
            if (NodeKind(lvalue) == NK_VAR)
                cc_late_keyed(f, NodeVarObj(lvalue), n);
            if (NodeKind(lvalue) == NK_MEMBER)
                cc_late_keyed(
                    f,
                    cc_name_in(cc_enclosing(cc_unalias(f, NodeLhs(lvalue))),
                               cc_name_key(MemberName(NodeMember(lvalue)))),
                    n);
        }
    }
    CC_CHILDREN(n, count, kid);
    for (int i = 0; i < count; i++)
        cc_find_late(f, kid[i]);
}

[[cccc::comptime]] void cc_hold_shared(struct CcFn *f, struct CcKept *kept) {
    Type *type = MakePointer(GetType("char"));
    if (!f->calls)
        f->calls = MakeLocalVarUnique(GetType("long"));
    kept->lo    = MakeLocalVarUnique(type);
    kept->hi    = MakeLocalVarUnique(type);
    kept->end   = MakeLocalVarUnique(type);
    kept->value = MakeLocalVarUnique(type);
    kept->when  = MakeLocalVarUnique(GetType("long"));
    kept->at    = MakeLocalVarUnique(
        MakePointer(TypeUnqualified(NodeType(kept->slot))));
}

// Files the shared pointers under the names in their bounds.
[[cccc::comptime]] void cc_file_shared(struct CcFn *f) {
    for (int i = 0; i < f->nkept; i++) {
        struct CcKept *kept = &f->kept[i];
        if (!kept->shared)
            continue;
        kept->outlives = cc_outlives(f, kept);
        cc_file_names(f, kept, i + 1);
    }
}

// An allocation that is not compared where it is stored has a use too.
[[cccc::comptime]] void cc_want_allocated(struct CcFn *f) {
    for (int i = 0; i < f->nrun; i++) {
        struct CcRun  *run  = &f->run[i];
        struct CcKept *kept =
            run->alloc && run->anchor == run->store
                ? cc_slot_of(f, NodeLhs(run->store))
                : 0;
        if (kept)
            kept->wanted = true;
    }
}

// Every kept range starts out as no range.
[[cccc::comptime]] void cc_start_kept(struct CcFn *f) {
    for (int i = 0; i < f->nkept; i++) {
        struct CcKept *kept = &f->kept[i];
        if (!kept->lo)
            continue;
        Node *start = Quote("($1 = (char *)1, $2 = 0, $3 = 0)",
                            CopyNode(kept->lo), CopyNode(kept->hi),
                            CopyNode(kept->end));
        if (kept->value)
            start = MakeComma(start, Quote("($1 = 0, $2 = 0, $3 = 0)",
                                           CopyNode(kept->value),
                                           CopyNode(kept->when),
                                           CopyNode(kept->at)));
        if (kept->due)
            start = MakeComma(start, Quote("($1 = 0)", CopyNode(kept->due)));
        if (kept->object)
            start = MakeComma(start,
                              Quote("($1 = 0)", CopyNode(kept->object)));
        cc_prepend(f, MakeExprStmt(start));
    }
    if (f->calls)
        cc_prepend(f, Quote("$1 = 0;", CopyNode(f->calls)));
}

// Notes what `kept` was given: [lo, hi) and `held`, stored through `lvalue`.
[[cccc::comptime]] Node *cc_keep(struct CcFn *f, struct CcKept *kept,
                                 Node *lvalue, Node *held, Node *lo, Node *hi,
                                 Node *end) {
    Node *keep = Quote("($1 = $2, $3 = $4, $5 = $6)", CopyNode(kept->lo),
                       CopyNode(lo), CopyNode(kept->hi), CopyNode(hi),
                       CopyNode(kept->end), CopyNode(end));
    if (!kept->value)
        return keep;
    keep = MakeComma(keep, Quote("($1 = (char *)($2), $3 = $4, $5 = &($6))",
                                 CopyNode(kept->value), CopyNode(held),
                                 CopyNode(kept->when), CopyNode(f->calls),
                                 CopyNode(kept->at), CopyNode(lvalue)));
    if (kept->due)
        keep = MakeComma(keep, Quote("($1 = 0)", CopyNode(kept->due)));
    if (kept->object)
        keep = MakeComma(
            keep, Quote("($1 = &($2))", CopyNode(kept->object),
                        CopyNode(cc_enclosing(NodeLhs(lvalue)))));
    return keep;
}

// Clips a range read through `slot` to what it was last given. A shared one
// must be the same slot holding the same pointer, with no call since that may
// have resized it.
[[cccc::comptime]] void cc_clip_kept(struct CcFn *f, struct CcKept *kept,
                                     Node *slot, Node **before, Node *lo,
                                     Node **hi, Node **wide) {
    if (!kept->value) {
        cc_clip(lo, hi, wide, kept->lo, kept->hi, kept->end);
        return;
    }
    Node *first = MakeLocalVarUnique(MakePointer(GetType("char")));
    *before     = cc_then(
        *before, Quote("($1 = $2 == $3 && (const void *)&($4) == "
                           "(const void *)$5 && (const void *)($6) == "
                           "(const void *)$7 ? $8 : (char *)1)",
                           CopyNode(first), CopyNode(kept->when),
                           CopyNode(f->calls), CopyNode(slot),
                           CopyNode(kept->at), CopyNode(slot),
                           CopyNode(kept->value), CopyNode(kept->lo)));
    const char *none = "($1 == (char *)1 ? (char *)0 : $2)";
    cc_clip(lo, hi, wide, first,
            Quote(none, CopyNode(first), CopyNode(kept->hi)),
            Quote(none, CopyNode(first), CopyNode(kept->end)));
}

// Functions of the C library that leave every checked pointer as it was, and
// call nothing of the program's.
[[cccc::comptime]] bool cc_leaves_pointers(const char *name) {
    static const char *const names[] = {
        "printf",   "fprintf",  "dprintf",  "sprintf",   "snprintf",
        "vprintf",  "vfprintf", "vdprintf", "vsprintf",  "vsnprintf",
        "puts",     "fputs",    "putchar",  "putc",      "fputc",
        "fflush",   "perror",   "write",    "fwrite",    "read",
        "fread",    "fgets",    "getchar",  "getc",      "fgetc",
        "memcpy",   "memmove",  "memset",   "memcmp",    "memchr",
        "strlen",   "strnlen",  "strcpy",   "strncpy",   "strcat",
        "strncat",  "strcmp",   "strncmp",  "strchr",    "strrchr",
        "strstr",   "strspn",   "strcspn",  "strpbrk",   "strtok",
        "strerror", "strtol",   "strtoul",  "strtoll",   "strtoull",
        "strtod",   "strtof",   "atoi",     "atol",      "atoll",
        "atof",     "isalpha",  "isdigit",  "isalnum",   "isspace",
        "isupper",  "islower",  "ispunct",  "isprint",   "iscntrl",
        "isxdigit", "isgraph",  "toupper",  "tolower",   "abs",
        "labs",     "llabs",    "rand",     "srand",     "time",
        "clock",    "getenv",   "sqrt",     "pow",       "floor",
        "ceil",     "round",    "trunc",    "fabs",      "fmod",
        "fmin",     "fmax",     "exp",      "log",       "log2",
        "log10",    "sin",      "cos",      "tan",       "atan2",
        "malloc",   "calloc",   "free",     "aligned_alloc"};
    if (!strncmp(name, "__builtin_", 10))
        name += 10;
    for (int i = 0; i < (int)(sizeof names / sizeof *names); i++)
        if (*name == *names[i] && !strcmp(name, names[i]))
            return true;
    return false;
}

[[cccc::comptime]] Node *cc_forget_all(struct CcFn *f) {
    return Quote("($1 = $1 + 1)", CopyNode(f->calls));
}

// What `call` does to the shared ranges, to run just ahead of it.
[[cccc::comptime]] Node *cc_forget_called(struct CcFn *f, Node *call) {
    if (!f->calls || cc_helper_call(call))
        return 0;
    Obj *callee = cc_named_callee(call);
    if (!callee || ObjIsStatic(callee) || FnBody(callee) ||
        !cc_leaves_pointers(ObjName(callee)))
        return cc_forget_all(f);
    if (strcmp(ObjName(callee), "free"))
        return 0;
    // The struct itself may be what is freed, so it is not read at return.
    Node *forget = 0;
    for (int i = 0; i < f->nkept; i++)
        if (f->kept[i].due &&
            NodeKind(cc_slot_base(f->kept[i].slot)) == NK_DEREF)
            forget = cc_then(forget,
                             Quote("($1 = 0)", CopyNode(f->kept[i].due)));
    return forget;
}

// Whether `lvalue`, spelled otherwise, may be the pointer `kept` is about.
[[cccc::comptime]] bool cc_may_alias(struct CcKept *kept, Node *lvalue) {
    Node *slot = kept->slot;
    if (NodeKind(lvalue) == NK_DEREF) {
        Type *a = TypeBase(NodeType(slot)), *b = TypeBase(NodeType(lvalue));
        return TypeKind(a) == TypeKind(b) && TypeSize(a) == TypeSize(b);
    }
    if (NodeKind(lvalue) != NK_MEMBER || NodeKind(slot) != NK_MEMBER ||
        NodeMember(lvalue) != NodeMember(slot))
        return false;
    return NodeKind(cc_slot_base(slot)) == NK_DEREF ||
           NodeKind(cc_slot_base(lvalue)) == NK_DEREF;
}

// A store into a pointer that may be a shared one under another name, whose
// range then goes. `pure` says the address can be worked out twice.
[[cccc::comptime]] Node *cc_forget_aliases(struct CcFn *f, Node *assign,
                                           bool pure) {
    Node *lvalue = NodeLhs(assign), *forget = 0;
    if (!f->calls || TypeKind(NodeType(lvalue)) != TK_PTR || cc_steps(assign))
        return 0;
    struct CcKept *own = cc_kept_of(f, lvalue);
    int            met = 0;
    for (int i = 0; i < f->nkept; i++) {
        struct CcKept *kept = &f->kept[i];
        if (!kept->value || kept == own || !cc_may_alias(kept, lvalue))
            continue;
        if (!pure || ++met > 8)
            return cc_forget_all(f);
        forget = cc_then(forget,
                         Quote("((const void *)&($1) == (const void *)$2 "
                               "? ($3 = (char *)1, $4 = 0) : 0)",
                               CopyNode(lvalue), CopyNode(kept->at),
                               CopyNode(kept->lo), CopyNode(kept->hi)));
    }
    return forget;
}

// The late writes to the names in a shared pointer's bounds leave a comparison
// for when the function returns.
[[cccc::comptime]] Node *cc_mark_late(struct CcFn *f, Node *write) {
    Node *mark = 0;
    if (!f->nlate)
        return 0;
    for (int at = cc_map_slot(&f->late, write);
         (at = cc_map_find(&f->late, write, at)) >= 0;
         at = (at + 1) & f->late.mask)
        mark = cc_then(mark,
                       Quote("($1 = 1)",
                             CopyNode(f->kept[f->late.value[at] - 1].due)));
    return mark;
}

// Gives the chosen pointers their locals, and files the late writes.
[[cccc::comptime]] void cc_hold_late(struct CcFn *f) {
    for (int i = 0; i < f->nkept; i++)
        if (f->kept[i].shared && f->kept[i].wanted)
            cc_hold_shared(f, &f->kept[i]);
    // The table is in address order, which differs from run to run.
    for (int i = 0; i <= f->late.mask && f->nlate; i++)
        if (f->late.key[i])
            f->kept[f->late.value[i] - 1].late = true;
    for (int i = 0; i < f->nkept; i++) {
        struct CcKept *kept = &f->kept[i];
        if (!kept->late)
            continue;
        kept->due = MakeLocalVarUnique(GetType("int"));
        if (NodeKind(kept->slot) == NK_MEMBER)
            kept->object = MakeLocalVarUnique(MakePointer(TypeUnqualified(
                NodeType(cc_enclosing(NodeLhs(kept->slot))))));
    }
}

// The comparisons left for the end of the function, or NULL.
[[cccc::comptime]] Node *cc_due_checks(struct CcFn *f) {
    Node *checks = 0;
    for (int i = 0; f->nlate && i < f->nkept; i++) {
        struct CcKept *kept = &f->kept[i];
        if (!kept->due)
            continue;
        struct CcScope scope = {f->fn, 0, 0};
        if (kept->object)
            scope.object = Quote("(*$1)", CopyNode(kept->object));
        Node *check = cc_covers(kept->d, &scope, kept->value, kept->lo,
                                kept->hi, kept->end, false, 0);
        checks      = cc_then(
            checks, Quote("(($1 && $5 && $2 == $3 && (const void *)*$4 == "
                               "(const void *)$5) ? $6 : (void)0)",
                               CopyNode(kept->due), CopyNode(kept->when),
                               CopyNode(f->calls), CopyNode(kept->at),
                               CopyNode(kept->value), check));
    }
    return checks;
}

// Compares after the returned value is worked out.
[[cccc::comptime]] void cc_settle_return(struct CcFn *f, Node *ret) {
    Node *checks = cc_due_checks(f), *value = NodeLhs(ret);
    if (!checks)
        return;
    if (!value) {
        NodeSetLhs(ret, checks);
    } else if (TypeKind(NodeType(value)) == TK_VOID) {
        NodeSetLhs(ret, MakeComma(cc_move(value), checks));
    } else if (!cc_has_effects(value)) {
        NodeSetLhs(ret, MakeComma(checks, cc_move(value)));
    } else {
        Node *held = MakeLocalVarUnique(TypeUnqualified(NodeType(value)));
        Node *next = MakeAssign(held, cc_move(value));
        NodeSetLhs(ret, MakeComma(MakeComma(next, checks), CopyNode(held)));
    }
}

// Reaching the end of the body returns too.
[[cccc::comptime]] void cc_settle_end(struct CcFn *f) {
    Node *body = FnBody(f->fn);
    int   count = NodeChildCount(body);
    if (!count || cc_exits(body))
        return;
    Node *checks = cc_due_checks(f);
    if (checks)
        NodeSetNext(NodeChildAt(body, count - 1), MakeExprStmt(checks));
}

// ---- Dropped ranges ---------------------------------------------------------

// A write the runs do not cover: a pointer given something of unknown range,
// or a whole struct replaced, leaves no range.
[[cccc::comptime]] void cc_drop_kept(struct CcFn *f, Node *assign) {
    Node *lvalue = NodeLhs(assign), *drops = 0;
    bool  whole  = TypeKind(NodeType(lvalue)) == TK_STRUCT;
    struct CcKept *one = whole ? 0 : cc_kept_of(f, lvalue);
    for (int i = 0; i < (whole ? f->nkept : one != 0); i++) {
        struct CcKept *kept = whole ? &f->kept[i] : one;
        if (kept->lo && (!whole || cc_holds(lvalue, kept->slot)))
            drops = cc_then(drops, Quote("($1 = (char *)1, $2 = 0, $3 = 0)",
                                         CopyNode(kept->lo),
                                         CopyNode(kept->hi),
                                         CopyNode(kept->end)));
    }
    if (!drops)
        return;
    if (whole) {
        ReplaceNode(assign, MakeComma(drops, cc_move(assign)));
        return;
    }
    // After the value, which may read the pointer under its old range.
    Node *value = NodeRhs(assign);
    Node *held  = MakeLocalVarUnique(TypeUnqualified(NodeType(value)));
    Node *next  = MakeAssign(held, cc_move(value));
    NodeSetRhs(assign, MakeCast(MakeComma(MakeComma(next, drops),
                                          CopyNode(held)),
                                NodeType(value)));
}

#endif // __CCCC_CHECKED_KEPT_H
