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

// Follows every block through the flow graph, and reports. Part of
// <cccc/borrow.h>.

#ifndef __CCCC_BORROW_SOLVE_H
#define __CCCC_BORROW_SOLVE_H

#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <cccc/reflection.h>
#include <stdio.h>
#include <stdlib.h>

// What may have become of a block on the paths to here.
#define CBS_NONE  1  // not made, or nothing points to it any more
#define CBS_FRESH 2  // made, unless its allocator failed
#define CBS_LIVE  4  // made
#define CBS_FREED 8  // freed, or handed on
#define CBS_GONE  16 // someone else's to free, or no one's any more
#define CBS_MOVED 32 // freed if the realloc whose result is untested worked
#define CBS_NULL  64 // its allocator returned null
#define CBS_ENDED 128 // a call may have freed it with what owns it

#define CBS_OURS (CBS_FRESH | CBS_LIVE)

// What a slot may hold: CBV_* flags, then up to four blocks, by number, in
// ascending order. What does not fit is CBV_OTHER.
#define CB_ID_BITS  15
#define CB_ID_FIRST 3
#define CB_ID_MASK  32767
#define CB_FLAGS    7
#define CB_MAX_STATE 16000000 // longs, over a function with loops

#define CB_EACH_ID(id, value)                                                  \
    for (unsigned long rest_##id = (value) >> CB_ID_FIRST, id;                 \
         rest_##id && (id = (rest_##id & CB_ID_MASK) - 1, true);               \
         rest_##id >>= CB_ID_BITS)

#define CB_ONE(id) (((unsigned long)(id) + 1) << CB_ID_FIRST)

struct CbRun {
    struct CbFn   *f;
    unsigned long *slot, *object;
    unsigned long *owner; // for each block, the blocks it was found in
    unsigned long *moved; // the untested realloc's block + 1, or 0
    Node         **made, **freed, **ended;
    int           *seen, search; // blocks this search has looked at
    bool          *handed;
    bool          *vague; // nothing says whether it was made, or whose it is
    bool          *told; // slots and blocks already reported
    bool           report, dead;
};

[[cccc::comptime]] bool cb_holds(unsigned long value, unsigned long id) {
    CB_EACH_ID(at, value)
        if (at == id)
            return true;
    return false;
}

// `value` and `more` together. A block that does not fit is given up.
[[cccc::comptime]] unsigned long cb_union(unsigned long value,
                                          unsigned long more,
                                          unsigned long *object) {
    if ((value | more) < 8 || value == more)
        return value | more;
    unsigned long out = 0, a = value >> CB_ID_FIRST, b = more >> CB_ID_FIRST;
    int           shift = CB_ID_FIRST;
    unsigned long flags = (value | more) & CB_FLAGS;
    while (a || b) {
        unsigned long x = a & CB_ID_MASK, y = b & CB_ID_MASK;
        unsigned long id = !y || (x && x < y) ? x : y;
        if (x == id)
            a >>= CB_ID_BITS;
        if (y == id)
            b >>= CB_ID_BITS;
        if (shift < 63) {
            out |= id << shift;
            shift += CB_ID_BITS;
        } else {
            flags |= CBV_OTHER;
            if (object)
                object[id - 1] |= CBS_GONE;
        }
    }
    return out | flags;
}

[[cccc::comptime]] bool cb_held(struct CbRun *r, unsigned long id, int but) {
    for (int i = 0; i < r->f->nslot; i++)
        if (r->slot[i] > CB_FLAGS && i != but && cb_holds(r->slot[i], id))
            return true;
    return false;
}

// ---- Reports ---------------------------------------------------------------

[[cccc::comptime]] const char *cb_path(Node *n) {
    n        = cb_uncast(n);
    int kind = NodeKind(n);
    if (kind == NK_VAR)
        return ObjName(NodeVarObj(n));
    char *text = malloc(256);
    if (kind == NK_DEREF) {
        snprintf(text, 256, "*%s", cb_path(NodeLhs(n)));
        return text;
    }
    Node       *base  = cb_uncast(NodeLhs(n));
    const char *name  = NodeMember(n) ? MemberName(NodeMember(n)) : 0;
    bool        arrow = NodeKind(base) == NK_DEREF;
    if (!name || !*name)
        return cb_path(base);
    snprintf(text, 256, "%s%s%s", cb_path(arrow ? NodeLhs(base) : base),
             arrow ? "->" : ".", name);
    return text;
}

[[cccc::comptime]] const char *cb_name(struct CbRun *r, int slot) {
    struct CbSlot *s = &r->f->slot[slot];
    if (!s->path && !s->var)
        return "this value";
    char *text = malloc(256);
    snprintf(text, 256, "'%s'", s->path ? cb_path(s->path) : ObjName(s->var));
    return text;
}

[[cccc::comptime]] bool cb_strict(struct CbRun *r, Node *at) {
    if (at && NodeRegion(at, "unsafe"))
        return false;
    return at ? NodeRegion(at, "borrowed") : r->f->strict;
}

[[cccc::comptime]] void cb_report(Node *at, const char *format,
                                  const char *name) {
    const char *mode = PluginOption("borrow");
    if (mode && !strcmp(mode, "warn"))
        MacroUserWarningAt(at, format, name);
    else
        MacroReportAt(at, format, name);
}

// Notes where a block in `value` went, and returns whether it was handed on.
[[cccc::comptime]] bool cb_note_freed(struct CbRun *r, unsigned long value) {
    CB_EACH_ID(id, value)
        if (r->object[id] & (CBS_FREED | CBS_MOVED) && r->freed[id]) {
            MacroNoteAt(r->freed[id], r->handed[id] ? "handed on" : "freed");
            return r->handed[id];
        }
    return false;
}

// Whether this is the first report about the blocks in `value`, or `slot`.
[[cccc::comptime]] bool cb_first(struct CbRun *r, int slot,
                                 unsigned long value) {
    bool first = !r->told[slot];
    if (value > CB_FLAGS) {
        first = false;
        CB_EACH_ID(id, value) {
            first                          = first || !r->told[r->f->nslot + id];
            r->told[r->f->nslot + id] = true;
        }
    } else
        r->told[slot] = true;
    return first;
}

#define CBU_DEREF 0 // read or written through
#define CBU_PASS  1 // handed over as it is, which null may be
#define CBU_FREE  2

// Reports the use of `slot` if every value it may have is wrong, or, in
// @borrowed code, if any is.
[[cccc::comptime]] void cb_use(struct CbRun *r, int slot, int use, Node *at) {
    unsigned long value = r->slot[slot];
    bool good = value & CBV_OTHER, freed = false, ended = false,
         null = value & CBV_NULL,
         unset = value & CBV_UNSET;
    CB_EACH_ID(id, value) {
        unsigned long s = r->object[id];
        if (s & (CBS_OURS | CBS_GONE))
            good = true;
        if (s & (CBS_FREED | CBS_MOVED))
            freed = true;
        if (s & CBS_ENDED)
            ended = true;
        if (s & (CBS_NULL | CBS_FRESH))
            null = true;
    }
    if (use != CBU_DEREF) {
        good = good || null;
        null = false;
    }
    if (!freed && !null && !unset && !ended)
        return;
    if (good && !cb_strict(r, at))
        return;
    if (!cb_first(r, slot, value))
        return;
    const char *name = cb_name(r, slot);
    if (freed) {
        if (cb_note_freed(r, value))
            cb_report(at,
                      good ? "%s may be used after it was handed on"
                           : "%s is used after it was handed on",
                      name);
        else if (use == CBU_FREE)
            cb_report(at, good ? "%s may already be freed" : "%s is freed twice",
                      name);
        else
            cb_report(at,
                      good ? "%s may be used after it was freed"
                           : "%s is used after it was freed",
                      name);
    } else if (ended) {
        CB_EACH_ID(id, value)
            if (r->object[id] & CBS_ENDED) {
                MacroNoteAt(r->ended[id], "may be freed");
                break;
            }
        cb_report(at, "%s may be used after a call that can free it", name);
    } else if (unset)
        cb_report(at,
                  good ? "%s may be used before it is set"
                       : "%s is used before it is set",
                  name);
    else
        cb_report(at, good ? "%s may be null here" : "%s is null here", name);
}

// In @borrowed code, reports an owner in `slot` that goes where it cannot be
// followed.
[[cccc::comptime]] void cb_untold(struct CbRun *r, int slot,
                                  unsigned long value, Node *at,
                                  const char *format) {
    if (!r->report || !cb_strict(r, at))
        return;
    CB_EACH_ID(id, value)
        if (r->object[id] & (CBS_OURS | CBS_MOVED)) {
            if (!cb_first(r, slot, value))
                return;
            if (r->made[id])
                MacroNoteAt(r->made[id], "allocated");
            cb_report(at, format, cb_name(r, slot));
            return;
        }
}

#define CBL_SILENT 0
#define CBL_SCOPE  1
#define CBL_SET    2

// `slot` was the last to hold block `id`.
[[cccc::comptime]] void cb_leak(struct CbRun *r, int slot, unsigned long id,
                                Node *at, int why) {
    unsigned long s = r->object[id];
    if (!(s & (CBS_OURS | CBS_MOVED)))
        return;
    bool  certain = !(s & ~(unsigned long)CBS_OURS);
    Node *made    = r->made[id];
    Node *where   = at ? at : made;
    if (!certain && (r->vague[id] || !cb_strict(r, where)))
        return;
    if (!where)
        where = FnBody(r->f->fn);
    const char *name = cb_name(r, slot);
    if (!r->f->slot[slot].var) {
        cb_report(made ? made : where,
                  certain ? "%s is never freed" : "%s may never be freed",
                  "what this call returns");
        return;
    }
    if (made && where != made)
        MacroNoteAt(made, "allocated");
    if (s & CBS_MOVED)
        cb_report(where, "%s is lost if this realloc fails", name);
    else if (why == CBL_SET)
        cb_report(where,
                  certain ? "%s is set again before what it points to is freed"
                          : "%s may be set again before what it points to is "
                            "freed",
                  name);
    else if (at)
        cb_report(where,
                  certain ? "%s is not freed before this return"
                          : "%s may not be freed before this return",
                  name);
    else
        cb_report(where,
                  certain ? "%s is not freed before its scope ends"
                          : "%s may not be freed before its scope ends",
                  name);
}

// ---- Steps -----------------------------------------------------------------

[[cccc::comptime]] void cb_give_up(struct CbRun *r, unsigned long value) {
    CB_EACH_ID(id, value) {
        unsigned long s = r->object[id];
        if (s & (CBS_OURS | CBS_MOVED))
            r->object[id] =
                (s & ~(unsigned long)(CBS_OURS | CBS_MOVED)) | CBS_GONE;
    }
}

[[cccc::comptime]] void cb_set(struct CbRun *r, int slot, unsigned long value,
                               Node *at, int why) {
    struct CbSlot *s = &r->f->slot[slot];
    if (s->lost) {
        cb_untold(r, slot, value, at,
                  "%s cannot be followed, since its address is taken");
        cb_give_up(r, value);
        value = CBV_OTHER;
    }
    unsigned long old = r->slot[slot];
    r->slot[slot]     = value;
    if (old > CB_FLAGS && old != value)
        CB_EACH_ID(id, old) {
            if (cb_held(r, id, -1))
                continue;
            if (r->report && why != CBL_SILENT && !s->place)
                cb_leak(r, slot, id, at, why);
            r->object[id] = CBS_NONE;
        }
    for (int i = s->places; i >= 0; i = r->f->slot[i].next)
        if (r->slot[i] != CBV_OTHER)
            cb_set(r, i, CBV_OTHER, at, CBL_SILENT);
}

// `value` with block `id` as `id + 1`, and that one as unknown.
[[cccc::comptime]] unsigned long cb_shift(unsigned long value, int id) {
    bool newest = cb_holds(value, id), older = cb_holds(value, id + 1);
    if (!newest && !older)
        return value;
    unsigned long out   = value & CB_FLAGS;
    int           shift = CB_ID_FIRST;
    CB_EACH_ID(at, value) {
        if (at == id + 1)
            continue;
        out |= (at + 1 + (at == id)) << shift;
        shift += CB_ID_BITS;
    }
    return out | (older ? CBV_OTHER : 0);
}

// Starts block `id` again. What it was before becomes block `id + 1`, and that
// one, if anything still holds it, becomes unknown.
[[cccc::comptime]] void cb_renew(struct CbRun *r, int id) {
    unsigned long *o = r->object;
    if (o[id] | o[id + 1]) {
        bool held = false;
        for (int i = 0; i < r->f->nslot; i++) {
            unsigned long value = r->slot[i];
            if (value <= CB_FLAGS)
                continue;
            held       = held || cb_holds(value, id);
            r->slot[i] = cb_shift(value, id);
        }
        for (int i = 0; i < r->f->nobject; i++)
            if (r->owner[i] > CB_FLAGS)
                r->owner[i] = cb_shift(r->owner[i], id);
        r->owner[id + 1] = r->owner[id];
        r->ended[id + 1] = r->ended[id];
        o[id + 1] = held ? o[id] : CBS_NONE;
        if (*r->moved == id + 1)
            *r->moved = held ? id + 2 : 0;
        else if (*r->moved == id + 2)
            *r->moved = 0;
        r->freed[id + 1]  = r->freed[id];
        r->handed[id + 1] = r->handed[id];
    }
    o[id]        = CBS_NONE;
    r->owner[id] = 0;
}

// The untested realloc worked, failed, or will not be known to have.
[[cccc::comptime]] void cb_settle_move(struct CbRun *r, bool worked,
                                       bool failed) {
    for (int i = 0; i < r->f->nobject; i++) {
        unsigned long s = r->object[i];
        if (!(s & CBS_MOVED))
            continue;
        if (failed)
            r->object[i] = s & ~(unsigned long)CBS_MOVED;
        else if (worked)
            r->object[i] = (s & (CBS_NONE | CBS_NULL)) | CBS_FREED;
        else
            r->object[i] = (s & ~(unsigned long)CBS_MOVED) | CBS_FREED;
    }
    *r->moved = 0;
}

// Whether `slot` holds one block and nothing else.
[[cccc::comptime]] bool cb_exact(unsigned long value) {
    return !(value & CB_FLAGS) && value && !(value >> (CB_ID_FIRST + CB_ID_BITS));
}

// ---- Owners ----------------------------------------------------------------

#define CBF_ANY    0 // one of the blocks in `value`
#define CBF_GLOBAL 1 // what a global holds
#define CBF_FIXED  2 // what may not be changed here

// The first block of a kind among `id`'s owners, their owners and so on, or -1.
[[cccc::comptime]] int cb_find_owner(struct CbRun *r, unsigned long id,
                                     int kind, unsigned long value) {
    CB_EACH_ID(from, r->owner[id]) {
        if (r->seen[from] == r->search)
            continue;
        r->seen[from] = r->search;
        int origin    = r->f->origin[from];
        if (kind == CBF_ANY ? cb_holds(value, from)
                            : origin >= 0 && (kind == CBF_GLOBAL
                                                  ? r->f->slot[origin].global
                                                  : r->f->slot[origin].fixed))
            return from;
        int found = cb_find_owner(r, from, kind, value);
        if (found >= 0)
            return found;
    }
    return -1;
}

[[cccc::comptime]] bool cb_reaches(struct CbRun *r, unsigned long id,
                                   unsigned long value) {
    r->search++;
    return cb_find_owner(r, id, CBF_ANY, value) >= 0;
}

// Whether what owns block `id` may free it: it is in an @owned place.
[[cccc::comptime]] bool cb_ends(struct CbRun *r, unsigned long id) {
    int from = r->f->origin[id];
    return (from < 0 || r->f->slot[from].owned) &&
           r->object[id] & ~(unsigned long)(CBS_NONE | CBS_NULL);
}

[[cccc::comptime]] void cb_end(struct CbRun *r, unsigned long id, Node *at) {
    r->object[id] |= CBS_ENDED;
    r->ended[id] = at;
}

[[cccc::comptime]] void cb_change(struct CbRun *r, struct CbStep *s) {
    unsigned long value = r->slot[s->a];
    Node         *arg   = CallArgAt(s->at, s->b);
    if (value <= CB_FLAGS)
        return;
    for (int id = 0; id < r->f->nobject; id++) {
        // A list walked in a loop holds nodes that own each other: what is
        // passed itself stays.
        if (r->owner[id] <= CB_FLAGS || cb_holds(value, id) ||
            !cb_ends(r, id) || !cb_reaches(r, id, value))
            continue;
        int from = r->f->origin[id];
        if (from < 0 || !r->f->slot[from].path ||
            !cb_apart(arg, r->f->slot[from].path))
            cb_end(r, id, s->at);
    }
    if (!r->report || !cb_strict(r, s->at))
        return;
    CB_EACH_ID(id, value) {
        int origin = r->f->origin[id], fixed = id;
        if (origin < 0 || !r->f->slot[origin].fixed) {
            r->search++;
            fixed = cb_find_owner(r, id, CBF_FIXED, 0);
        }
        if (fixed >= 0) {
            cb_report(s->at,
                      "%s is const, so this call may not change what it leads "
                      "to",
                      cb_name(r, r->f->origin[fixed]));
            return;
        }
    }
}

[[cccc::comptime]] void cb_globals(struct CbRun *r, Node *at) {
    for (int id = 0; id < r->f->nobject; id++) {
        if (!cb_ends(r, id))
            continue;
        int from = r->f->origin[id];
        r->search++;
        if ((from >= 0 && r->f->slot[from].global) ||
            cb_find_owner(r, id, CBF_GLOBAL, 0) >= 0)
            cb_end(r, id, at);
    }
}

[[cccc::comptime]] void cb_overlap(struct CbRun *r, struct CbStep *s) {
    if (!r->report || !cb_strict(r, s->at))
        return;
    unsigned long a = r->slot[s->a], b = r->slot[s->b];
    bool          meet = false;
    CB_EACH_ID(id, a) {
        meet = meet || cb_holds(b, id);
        if (s->c & CBC_SECOND && cb_ends(r, id))
            meet = meet || cb_reaches(r, id, b);
    }
    if (s->c & CBC_FIRST)
        CB_EACH_ID(id, b)
            meet = meet || (cb_ends(r, id) && cb_reaches(r, id, a));
    if (!meet)
        return;
    char *text = malloc(64);
    snprintf(text, 64, "arguments %d and %d", CBC_FIRST_ARG(s->c) + 1,
             CBC_SECOND_ARG(s->c) + 1);
    cb_report(s->at, "%s reach the same owner, and this call may change it",
              text);
}

// The member block `id` was read from may be the same as another's.
[[cccc::comptime]] void cb_end_twins(struct CbRun *r, unsigned long id,
                                     Node *at) {
    int from = r->f->origin[id];
    if (from < 0 || !r->f->slot[from].path || r->owner[id] <= CB_FLAGS)
        return;
    Node *path = cb_uncast(r->f->slot[from].path);
    if (NodeKind(path) != NK_MEMBER)
        return;
    for (int i = 0; i < r->f->nplace; i++) {
        struct CbSlot *s = &r->f->slot[r->f->place[i]];
        if (!s->path || r->f->place[i] == from || !s->owned)
            continue;
        Node *other = cb_uncast(s->path);
        if (NodeKind(other) != NK_MEMBER ||
            NodeMember(other) != NodeMember(path))
            continue;
        for (int twin = s->known; twin < s->known + 2; twin++) {
            bool same = false;
            CB_EACH_ID(owner, r->owner[id])
                same = same || cb_holds(r->owner[twin], owner);
            if (same && cb_ends(r, twin))
                cb_end(r, twin, at);
        }
    }
}

// Handing on block `from` hands on what its @owned members hold.
[[cccc::comptime]] void cb_hand_members(struct CbRun *r, unsigned long from,
                                        Node *at) {
    for (int i = 0; i < r->f->nplace; i++) {
        struct CbSlot *s     = &r->f->slot[r->f->place[i]];
        unsigned long  value = r->slot[r->f->place[i]];
        if (!s->owned || s->base < 0 || !cb_exact(value) ||
            r->slot[s->base] != CB_ONE(from))
            continue;
        unsigned long id = (value >> CB_ID_FIRST) - 1;
        if (id == from || (r->object[id] & ~(unsigned long)CBS_ENDED) != CBS_GONE)
            continue;
        r->object[id] = CBS_FREED;
        r->freed[id]  = at;
        r->handed[id] = true;
        cb_hand_members(r, id, at);
    }
}

// Whether block `id` is a struct's own memory.
[[cccc::comptime]] bool cb_is_whole(struct CbRun *r, unsigned long id) {
    int from = r->f->origin[id];
    return from >= 0 && r->f->slot[from].whole;
}

// Whether block `id` belongs to someone who may not be the one freeing it.
[[cccc::comptime]] bool cb_not_owned(struct CbRun *r, unsigned long id) {
    int from = r->f->origin[id];
    return r->object[id] & CBS_GONE && !r->vague[id] &&
           !(from >= 0 && r->f->slot[from].owned);
}

[[cccc::comptime]] void cb_release(struct CbRun *r, struct CbStep *s) {
    unsigned long *slot = &r->slot[s->a];
    if (r->report)
        cb_use(r, s->a, CBU_FREE, s->at);
    bool exact = cb_exact(*slot);
    if (r->report && !r->f->slot[s->a].owned && cb_strict(r, s->at))
        CB_EACH_ID(id, *slot)
            if (cb_not_owned(r, id) && cb_first(r, s->a, *slot))
                cb_report(s->at, "%s is not owned here", cb_name(r, s->a));
    if (r->report && cb_strict(r, s->at))
        CB_EACH_ID(id, *slot) {
            r->search++;
            int fixed = cb_find_owner(r, id, CBF_FIXED, 0);
            if (fixed >= 0) {
                cb_report(s->at,
                          "%s is const, so what it leads to may not be freed",
                          cb_name(r, r->f->origin[fixed]));
                break;
            }
        }
    CB_EACH_ID(id, *slot) {
        unsigned long now = r->object[id];
        if (!(now & ~(unsigned long)(CBS_NONE | CBS_NULL)))
            continue;
        if (exact && s->b)
            cb_hand_members(r, id, s->at);
        cb_end_twins(r, id, s->at);
        if (cb_is_whole(r, id))
            continue;
        r->object[id] = exact || !cb_held(r, id, s->a)
                            ? (now & CBS_NONE) | CBS_FREED
                            : now | CBS_FREED;
        r->freed[id]  = s->at;
        r->handed[id] = s->b;
    }
    // Freeing null does nothing, but doing it again is wrong for every other
    // value it had.
    if (*slot & ~(unsigned long)(CBV_NULL | CBV_UNSET))
        *slot &= ~(unsigned long)CBV_NULL;
    if (*slot & CBV_OTHER && !r->f->slot[s->a].lost) {
        cb_renew(r, s->c);
        r->object[s->c] = CBS_FREED;
        r->freed[s->c]  = s->at;
        r->handed[s->c] = s->b;
        *slot = cb_union(*slot & ~(unsigned long)CBV_OTHER, CB_ONE(s->c),
                         r->object);
    }
}

[[cccc::comptime]] void cb_null(struct CbRun *r, int slot) {
    unsigned long value = r->slot[slot];
    bool          exact = cb_exact(value), can = value & CB_FLAGS;
    CB_EACH_ID(id, value)
        if (r->object[id] & ~(unsigned long)(CBS_LIVE | CBS_NONE) &&
            !cb_is_whole(r, id))
            can = true;
    if (!can) {
        r->dead = true;
        return;
    }
    if (exact && *r->moved && value == CB_ONE(*r->moved - 1))
        cb_settle_move(r, false, true);
    CB_EACH_ID(id, value) {
        unsigned long s = r->object[id];
        if (!cb_held(r, id, slot))
            r->object[id] = CBS_NONE;
        else
            r->object[id] = exact ? CBS_NULL : CBS_NULL | s;
    }
    r->slot[slot] = CBV_NULL;
}

[[cccc::comptime]] void cb_not_null(struct CbRun *r, int slot) {
    unsigned long value = r->slot[slot] & ~(unsigned long)CBV_NULL;
    unsigned long out   = value & CB_FLAGS;
    int           shift = CB_ID_FIRST;
    CB_EACH_ID(id, value)
        if (r->object[id] & ~(unsigned long)(CBS_NONE | CBS_NULL)) {
            out |= (id + 1) << shift;
            shift += CB_ID_BITS;
        }
    if (!out) {
        r->dead = true;
        return;
    }
    r->slot[slot] = out;
    bool exact    = cb_exact(out);
    if (exact && *r->moved && out == CB_ONE(*r->moved - 1))
        cb_settle_move(r, true, false);
    CB_EACH_ID(id, out) {
        unsigned long s = r->object[id];
        if (s & CBS_FRESH && (exact || !cb_held(r, id, slot)))
            s = (s & ~(unsigned long)CBS_FRESH) | CBS_LIVE;
        if (exact)
            s &= ~(unsigned long)(CBS_NONE | CBS_NULL);
        r->object[id] = s;
    }
}

[[cccc::comptime]] void cb_do(struct CbRun *r, struct CbStep *s) {
    int a = s->a;
    switch (s->op) {
        case CBO_SET:
            cb_set(r, a, r->f->slot[a].lost ? CBV_OTHER : s->b, s->at, CBL_SET);
            break;
        case CBO_COPY:
            cb_set(r, a, r->slot[s->b], s->at, CBL_SET);
            if (r->f->slot[a].owned && r->f->slot[a].base >= 0)
                CB_EACH_ID(id, r->slot[a])
                    r->owner[id] = cb_union(
                        r->owner[id], r->slot[r->f->slot[a].base], 0);
            break;
        case CBO_KNOW: {
            if (!(r->slot[a] & CBV_OTHER) || r->f->slot[a].lost)
                break;
            int base = r->f->slot[a].base;
            cb_renew(r, s->c);
            r->object[s->c] =
                CBS_GONE | (r->f->slot[a].nullable ? CBS_NULL : 0);
            r->owner[s->c] = base >= 0 ? r->slot[base] : 0;
            r->slot[a] = cb_union(r->slot[a] & ~(unsigned long)CBV_OTHER,
                                  CB_ONE(s->c), r->object);
            break;
        }
        case CBO_CHANGE:
            cb_change(r, s);
            break;
        case CBO_OVERLAP:
            cb_overlap(r, s);
            break;
        case CBO_GLOBALS:
            cb_globals(r, s->at);
            break;
        case CBO_EMPTY:
            CB_EACH_ID(id, r->slot[a])
                r->owner[id] = 0;
            break;
        case CBO_ALLOC:
        case CBO_EXTERN:
            cb_renew(r, s->c);
            r->object[s->c] =
                s->op == CBO_EXTERN
                    ? CBS_GONE | (s->b == CBE_MAYBE ? CBS_NULL : 0)
                : s->b == CBA_MADE  ? CBS_LIVE
                : s->b == CBA_TOLD  ? CBS_LIVE | CBS_NONE
                                    : CBS_FRESH;
            r->made[s->c] = r->made[s->c + 1] = s->at;
            r->vague[s->c] = r->vague[s->c + 1] =
                s->b == (s->op == CBO_ALLOC ? CBA_TOLD : CBE_UNTOLD);
            cb_set(r, a, CB_ONE(s->c), s->at, CBL_SET);
            break;
        case CBO_OWN: {
            unsigned long value = r->slot[a];
            if (value & CBV_OTHER && !r->f->slot[a].lost) {
                cb_renew(r, s->c);
                r->object[s->c] = CBS_FRESH;
                r->made[s->c] = r->made[s->c + 1] = s->at;
                r->slot[a] = cb_union(value & ~(unsigned long)CBV_OTHER,
                                      CB_ONE(s->c), r->object);
            }
            CB_EACH_ID(id, value)
                if (r->object[id] == CBS_GONE)
                    r->object[id] = CBS_LIVE;
                else if (r->object[id] == (CBS_GONE | CBS_NULL))
                    r->object[id] = CBS_FRESH;
            break;
        }
        case CBO_REALLOC: {
            if (r->report)
                cb_use(r, s->b, CBU_FREE, s->at);
            cb_renew(r, s->c);
            cb_settle_move(r, false, false);
            unsigned long value = r->slot[s->b];
            bool          exact = cb_exact(value);
            CB_EACH_ID(id, value) {
                if (!(r->object[id] & ~(unsigned long)(CBS_NONE | CBS_NULL)))
                    continue;
                r->object[id] |= exact || !cb_held(r, id, s->b) ? CBS_MOVED
                                                                : CBS_FREED;
                r->freed[id]  = s->at;
                r->handed[id] = false;
            }
            r->object[s->c] = CBS_FRESH;
            r->made[s->c] = r->made[s->c + 1] = s->at;
            *r->moved                         = s->c + 1;
            cb_set(r, a, CB_ONE(s->c), s->at, CBL_SET);
            break;
        }
        case CBO_RELEASE:
            cb_release(r, s);
            break;
        case CBO_DEREF:
            if (r->report)
                cb_use(r, a, CBU_DEREF, s->at);
            break;
        case CBO_PASS:
            if (r->report)
                cb_use(r, a, CBU_PASS, s->at);
            if (s->b != CBP_UNKNOWN)
                break;
            cb_untold(r, a, r->slot[a], s->at,
                      NodeKind(s->at) == NK_FUNCALL
                          ? "nothing says whether this call keeps %s; declare "
                            "it in @borrowed code, or the parameter @owned"
                          : "%s cannot be followed from here");
            cb_give_up(r, r->slot[a]);
            break;
        case CBO_RETURN:
        case CBO_STORE:
            if (r->report && (s->op == CBO_RETURN || s->b))
                cb_use(r, a, CBU_PASS, s->at);
            if (!s->b)
                cb_untold(r, a, r->slot[a], s->at,
                          s->op == CBO_RETURN
                              ? "%s is owned, but the result of this function "
                                "is not declared @owned"
                              : "%s is owned, but is stored where nothing is "
                                "declared @owned");
            cb_give_up(r, r->slot[a]);
            break;
        case CBO_END:
            cb_set(r, a, r->f->slot[a].lost ? CBV_OTHER : CBV_UNSET, s->at,
                   CBL_SCOPE);
            break;
        case CBO_ISNULL:
            if (!r->f->slot[a].lost)
                cb_null(r, a);
            break;
        case CBO_NOTNULL:
            if (!r->f->slot[a].lost)
                cb_not_null(r, a);
            break;
        case CBO_LOSE:
            cb_give_up(r, r->slot[a]);
            cb_set(r, a, CBV_OTHER, s->at, CBL_SILENT);
            break;
        case CBO_LOSEALL:
            for (int i = 0; i < r->f->nplace; i++)
                if (r->slot[r->f->place[i]] != CBV_OTHER)
                    cb_set(r, r->f->place[i], CBV_OTHER, s->at, CBL_SILENT);
            break;
        case CBO_FORGET:
            cb_set(r, a, CBV_OTHER, s->at, CBL_SILENT);
            break;
    }
}

// ---- The fixpoint ----------------------------------------------------------

// Adds `from` to `into`, and returns whether that changed it.
[[cccc::comptime]] bool cb_join(struct CbFn *f, unsigned long *into,
                                unsigned long *from) {
    int blocks = f->nslot + f->nobject, total = blocks + f->nobject;
    if (!memcmp(into, from, (total + 1) * sizeof *into))
        return false;
    bool           changed = false;
    unsigned long *object  = into + f->nslot;
    for (int i = 0; i < f->nslot; i++) {
        if (into[i] == from[i])
            continue;
        unsigned long both = cb_union(into[i], from[i], object);
        changed            = changed || both != into[i];
        into[i]            = both;
    }
    for (int i = f->nslot; i < blocks; i++) {
        if (into[i] == from[i])
            continue;
        unsigned long both = (into[i] ? into[i] : CBS_NONE) |
                             (from[i] ? from[i] : CBS_NONE);
        changed = changed || both != into[i];
        into[i] = both;
    }
    for (int i = blocks; i < total; i++) {
        if (into[i] == from[i])
            continue;
        unsigned long both = cb_union(into[i], from[i], 0);
        changed            = changed || both != into[i];
        into[i]            = both;
    }
    if (into[total] != from[total] && into[total]) {
        into[total] = 0;
        changed     = true;
    }
    return changed;
}

// The blocks that can be reached, each after those that lead to it but for
// loops. Returns how many.
[[cccc::comptime]] int cb_order(struct CbFn *f, int *order) {
    int  *stack = malloc((f->nblock + 1) * sizeof *stack);
    int  *next  = malloc((f->nblock + 1) * sizeof *next);
    int   depth = 0, at = f->nblock;
    for (int i = 0; i < f->nblock; i++)
        next[i] = -2;
    stack[depth++] = 0;
    next[0]        = f->block[0].edge;
    while (depth) {
        int block = stack[depth - 1];
        int edge  = next[block];
        if (edge < 0) {
            order[--at] = block;
            depth--;
            continue;
        }
        next[block] = f->edge[edge].next;
        int to      = f->edge[edge].to;
        if (next[to] == -2) {
            next[to]       = f->block[to].edge;
            stack[depth++] = to;
        }
    }
    int count = f->nblock - at;
    memmove(order, order + at, count * sizeof *order);
    free(stack);
    free(next);
    return count;
}

[[cccc::comptime]] void cb_solve(struct CbFn *f) {
    int  held = f->nslot + f->nobject, total = held + f->nobject;
    long bytes = (total + 1) * sizeof(unsigned long);
    if (!f->nslot || f->nobject >= CB_ID_MASK)
        return;
    int  *order = malloc((f->nblock + 1) * sizeof *order);
    int   count = cb_order(f, order);
    // Without loops one walk does it all, and needs only the states ahead.
    bool loops = false;
    int *place = calloc(f->nblock, sizeof *place);
    for (int k = 0; k < count; k++)
        place[order[k]] = k;
    for (int k = 0; k < count && !loops; k++)
        for (int e = f->block[order[k]].edge; e >= 0; e = f->edge[e].next)
            loops = loops || place[f->edge[e].to] <= k;
    free(place);
    if (loops && (long)count * (held + 1) > CB_MAX_STATE) {
        if (f->strict)
            cb_report(FnBody(f->fn), "%s is too large to check",
                      ObjName(f->fn));
        free(order);
        return;
    }
    unsigned long **in    = calloc(f->nblock, sizeof *in);
    bool           *dirty = calloc(f->nblock, 1);
    unsigned long  *now   = malloc(bytes);
    struct CbRun    r     = {f, now, now + f->nslot, now + held, now + total};
    r.made                = calloc(f->nobject + 1, sizeof *r.made);
    r.freed               = calloc(f->nobject + 1, sizeof *r.freed);
    r.ended               = calloc(f->nobject + 1, sizeof *r.ended);
    r.seen                = calloc(f->nobject + 1, sizeof *r.seen);
    r.handed              = calloc(f->nobject + 1, 1);
    r.vague               = calloc(f->nobject + 1, 1);
    r.told                = calloc(total + 1, 1);
    in[0]                 = calloc(total + 1, sizeof(unsigned long));
    for (int i = 0; i < f->nslot; i++) {
        struct CbSlot *s = &f->slot[i];
        in[0][i]         = s->whole ? CB_ONE(s->known) : CBV_OTHER;
        if (s->whole)
            in[0][f->nslot + s->known] = CBS_GONE;
    }
    dirty[0]   = true;
    bool again = true;
    r.report   = !loops;
    for (;;) {
        again = false;
        for (int k = 0; k < count; k++) {
            int block = order[k];
            if (!in[block] || !(dirty[block] || r.report))
                continue;
            dirty[block] = false;
            memcpy(now, in[block], bytes);
            r.dead             = false;
            struct CbStep *s   = &f->step[f->block[block].first];
            struct CbStep *end = s + f->block[block].count;
            for (; s < end && !r.dead; s++)
                cb_do(&r, s);
            if (!loops) {
                free(in[block]);
                in[block] = 0;
            }
            if (r.dead || (loops && r.report))
                continue;
            for (int e = f->block[block].edge; e >= 0; e = f->edge[e].next) {
                int to = f->edge[e].to;
                if (!in[to]) {
                    in[to] = malloc(bytes);
                    memcpy(in[to], now, bytes);
                } else if (!cb_join(f, in[to], now))
                    continue;
                dirty[to] = true;
                again     = true;
            }
        }
        if (r.report)
            break;
        r.report = !again;
    }
    for (int i = 0; i < f->nblock; i++)
        free(in[i]);
    free(in);
    free(dirty);
    free(now);
    free(order);
    free(r.made);
    free(r.freed);
    free(r.ended);
    free(r.seen);
    free(r.handed);
    free(r.vague);
    free(r.told);
}

#endif // __CCCC_BORROW_SOLVE_H
