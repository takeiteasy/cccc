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
#include <limits.h>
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
#define CBS_OVER  256 // a local whose scope has ended

#define CBS_PLACED 512 // made here, and only in @owned places that are followed
#define CBS_BLUR  1024 // not a state: nothing says what it still owns, or, for
                       // what a member held, that the member still owns it

#define CBS_OURS   (CBS_FRESH | CBS_LIVE)
#define CBS_THEIRS (CBS_GONE | CBS_PLACED)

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

// In an owner: the slot that a result was tied to has been set since.
#define CBW_LOOSE CBV_NULL

struct CbRun {
    struct CbFn   *f;
    unsigned long *slot, *object;
    unsigned long *owner; // for each block, the blocks it was found in
    unsigned long *moved; // the untested realloc's block + 1, or 0
    unsigned long *apart; // for each two rows, what they do not differ by
    unsigned long  changed; // what this call was given to change
    Node         **made, **freed, **ended;
    Node         **kept; // by shadow slot: the store it remembers
    int           *with; // for each result, the only slot it is tied to + 1
    int           *tied, *next; // by slot, the first of those results + 1
    int           *seen, search; // blocks this search has looked at
    bool          *handed;
    bool          *vague; // nothing says whether it was made, or whose it is
    bool          *told; // slots and blocks already reported
    bool           report, dead;
};

[[cccc::comptime]] unsigned long cb_state(struct CbRun *r, unsigned long id) {
    return r->object[id] & ~(unsigned long)CBS_BLUR;
}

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

#define CB_MAX_INSIDE 8 // a pointer walking down a tree is inside itself

// The slot of the struct or element that block `id` is, or NULL.
[[cccc::comptime]] struct CbSlot *cb_part_of(struct CbRun *r,
                                             unsigned long id) {
    int from = r->f->origin[id];
    return from >= 0 && r->f->slot[from].part ? &r->f->slot[from] : 0;
}

// `value` with what its parts are inside of.
[[cccc::comptime]] unsigned long cb_outer(struct CbRun *r,
                                          unsigned long value) {
    for (int i = 0; r->f->npart && i < CB_MAX_INSIDE; i++) {
        unsigned long out = value;
        CB_EACH_ID(id, value)
            if (cb_part_of(r, id))
                out = cb_union(out, r->owner[id] & ~(unsigned long)CB_FLAGS, 0);
        if (out == value)
            break;
        value = out;
    }
    return value;
}

[[cccc::comptime]] bool cb_held(struct CbRun *r, unsigned long id, int but) {
    for (int i = 0; i < r->f->nslot; i++)
        if (r->slot[i] > CB_FLAGS && i != but && !r->f->slot[i].part &&
            !r->f->slot[i].shadow &&
            (cb_holds(r->slot[i], id) ||
             (r->f->npart && cb_holds(cb_outer(r, r->slot[i]), id))))
            return true;
    return false;
}

// ---- Indexes ---------------------------------------------------------------

// What two index variables, or one and nothing, do not differ by is a set: a
// bit for each difference from -CB_FAR to CB_FAR, one below them for all that
// is less and one above for all that is more. With every bit set, no path gets
// here.
#define CB_FAR      15
#define CB_ROWS     9 // index variables that are compared, and one for constants
#define CB_GAP(by)                                                             \
    ((by) < -CB_FAR ? 0 : (by) > CB_FAR ? 2 * CB_FAR + 2 : (by) + CB_FAR + 1)
#define CB_GAPS     (2 * CB_FAR + 3)
#define CB_ALL_GAPS ((1UL << CB_GAPS) - 1)

// `set` for a first variable that is larger by `by`.
[[cccc::comptime]] unsigned long cb_move_gaps(unsigned long set, long by) {
    if (!set || set == CB_ALL_GAPS || !by)
        return set;
    if (by < -CB_GAPS || by > CB_GAPS)
        by = by < 0 ? -CB_GAPS : CB_GAPS;
    unsigned long out = 0;
    for (int at = 0; at < CB_GAPS; at++) {
        long from = at - by, low = from, high = from;
        // All of what the ends stand for has to be ruled out.
        if (at == 0)
            low = 0;
        else if (at == CB_GAPS - 1)
            high = CB_GAPS - 1;
        low       = low < 0 ? 0 : low >= CB_GAPS ? CB_GAPS - 1 : low;
        high      = high < 0 ? 0 : high >= CB_GAPS ? CB_GAPS - 1 : high;
        bool none = true;
        for (long k = low; k <= high; k++)
            none = none && set >> k & 1;
        out |= (unsigned long)none << at;
    }
    return out;
}

[[cccc::comptime]] unsigned long *cb_gaps(struct CbRun *r, int a, int b) {
    return a > b ? &r->apart[a * (a - 1) / 2 + b]
                 : &r->apart[b * (b - 1) / 2 + a];
}

// The same set for the two variables the other way round.
[[cccc::comptime]] unsigned long cb_turn_gaps(unsigned long set) {
    if (!set || set == CB_ALL_GAPS)
        return set;
    unsigned long out = 0;
    for (int at = 0; at < CB_GAPS; at++)
        out |= (set >> at & 1) << (CB_GAPS - 1 - at);
    return out;
}

// What row `a` less row `b` is not.
[[cccc::comptime]] unsigned long cb_get_gaps(struct CbRun *r, int a, int b) {
    if (a == b)
        return CB_ALL_GAPS & ~(1UL << CB_GAP(0));
    unsigned long set = *cb_gaps(r, a, b);
    return a > b ? set : cb_turn_gaps(set);
}

[[cccc::comptime]] void cb_put_gaps(struct CbRun *r, int a, int b,
                                    unsigned long set) {
    *cb_gaps(r, a, b) = a > b ? set : cb_turn_gaps(set);
}

// The row of an index variable, of constants if it is -1, or -1.
[[cccc::comptime]] int cb_row(struct CbFn *f, int var) {
    return !f->nrow ? -1 : var < 0 ? 0 : f->index[var].row - 1;
}

// Index variable `s->a` is set.
[[cccc::comptime]] void cb_move_index(struct CbRun *r, struct CbStep *s) {
    int row = cb_row(r->f, s->a), from = s->b ? cb_row(r->f, s->b - 2) : -1;
    if (row < 0)
        return;
    for (int i = 0; i < r->f->nrow; i++)
        if (i != row)
            cb_put_gaps(r, row, i,
                        from < 0 ? 0
                                 : cb_move_gaps(cb_get_gaps(r, from, i), s->c));
}

// What the test of edge `e` rules out. Sets `*word` to where that is kept, if
// anything is.
[[cccc::comptime]] unsigned long cb_ruled_out(struct CbRun *r, struct CbEdge *e,
                                              unsigned long **word) {
    struct CbTest *t = &r->f->test[abs(e->test) - 1];
    int            a = cb_row(r->f, t->x), b = cb_row(r->f, t->y), op = t->op;
    if (a < 0 || b < 0 || a == b)
        return 0;
    bool holds = e->test > 0;
    // Of two numbers in another order, one is still not the other.
    if (t->weak && op != NK_NE) {
        if (holds != (op == NK_LT))
            return 0;
        op    = NK_NE;
        holds = true;
    }
    unsigned long out = 0;
    int           far = CB_FAR + 1;
    for (long by = -far; by <= far; by++) {
        // An end stands for all beyond it.
        long less = by == -far ? LONG_MIN / 2 : by,
             more = by == far ? LONG_MAX / 2 : by;
        bool may;
        if (op == NK_NE)
            may = holds ? less != more || by != t->by
                        : less <= t->by && t->by <= more;
        else {
            long limit = op == NK_LT ? t->by - 1 : t->by;
            may        = holds ? less <= limit : more > limit;
        }
        if (!may)
            out |= 1UL << CB_GAP(by);
    }
    *word = cb_gaps(r, a, b);
    return a > b ? out : cb_turn_gaps(out);
}

// Whether `x` and `y`, which choose elements of one array, are never the same.
[[cccc::comptime]] bool cb_differ(struct CbRun *r, struct CbIndex *x,
                                  struct CbIndex *y) {
    long gap = y->by - x->by, scale = x->var >= 0 ? x->scale : y->scale,
         size = x->size > y->size ? x->size : y->size;
    if (x->var == y->var)
        return (x->var < 0 || x->scale == y->scale) && gap &&
               (gap < 0 ? -gap : gap) >= size;
    int a = cb_row(r->f, x->var), b = cb_row(r->f, y->var);
    if (a < 0 || b < 0 || (y->var >= 0 && y->scale != scale) || scale <= 0 ||
        scale < size || gap % scale)
        return false;
    return cb_get_gaps(r, a, b) >> CB_GAP(gap / scale) & 1;
}

// Gives rows to the index variables that choose elements, and to those they are
// set from.
[[cccc::comptime]] void cb_choose_rows(struct CbFn *f) {
    bool any = false;
    for (int i = 0; i < f->nslot && !any; i++)
        any = f->slot[i].element && f->slot[i].index.var >= 0;
    if (!any)
        return;
    f->nrow = 1;
    for (int i = 0; i < f->nindex && f->nrow < CB_ROWS; i++)
        if (f->index[i].used && !f->index[i].lost)
            f->index[i].row = ++f->nrow;
    for (int count = 0; count != f->nrow;) {
        count = f->nrow;
        for (int i = 0; i < f->nstep && f->nrow < CB_ROWS; i++) {
            struct CbStep *s = &f->step[i];
            if (s->op != CBO_INDEX || s->b < 2 || !f->index[s->a].row)
                continue;
            struct CbIndexVar *from = &f->index[s->b - 2];
            if (!from->row && !from->lost)
                from->row = ++f->nrow;
        }
    }
}

// ---- Reports ---------------------------------------------------------------

[[cccc::comptime]] const char *cb_path(struct CbFn *f, Node *n) {
    n        = cb_uncast(n);
    int kind = NodeKind(n);
    if (kind == NK_VAR)
        return ObjName(NodeVarObj(n));
    char *text = malloc(256);
    if (kind != NK_MEMBER) {
        struct CbIndex index;
        const char    *from =
            cb_path(f, cb_element(f, kind == NK_DEREF ? NodeLhs(n) : n, &index));
        long size = index.size > 0 ? index.size : 1, by = index.by / size;
        if (!index.given)
            snprintf(text, 256, "*%s", from);
        else if (index.some || (index.var >= 0 && index.scale != size))
            snprintf(text, 256, "%s[...]", from);
        else if (index.var < 0)
            snprintf(text, 256, "%s[%ld]", from, by);
        else if (!by)
            snprintf(text, 256, "%s[%s]", from,
                     ObjName(f->index[index.var].var));
        else
            snprintf(text, 256, "%s[%s %c %ld]", from,
                     ObjName(f->index[index.var].var), by < 0 ? '-' : '+',
                     by < 0 ? -by : by);
        return text;
    }
    Node       *base  = cb_uncast(NodeLhs(n));
    const char *name  = NodeMember(n) ? MemberName(NodeMember(n)) : 0;
    // The members of a struct without a name are named from outside it.
    while (NodeKind(base) == NK_MEMBER && NodeMember(base) &&
           (!MemberName(NodeMember(base)) || !*MemberName(NodeMember(base))))
        base = cb_uncast(NodeLhs(base));
    bool        arrow = NodeKind(base) == NK_DEREF;
    if (arrow) {
        struct CbIndex index;
        cb_element(f, NodeLhs(base), &index);
        arrow = !index.given;
    }
    if (!name || !*name)
        return cb_path(f, base);
    const char *from = cb_path(f, arrow ? NodeLhs(base) : base);
    snprintf(text, 256, *from == '*' ? "(%s)%s%s" : "%s%s%s", from,
             arrow ? "->" : ".", name);
    return text;
}

[[cccc::comptime]] const char *cb_name(struct CbRun *r, int slot) {
    struct CbSlot *s = &r->f->slot[slot];
    if (!s->path && !s->var)
        return "this value";
    char *text = malloc(256);
    snprintf(text, 256, "'%s%s'", s->part ? "&" : "",
             s->path ? cb_path(r->f, s->path) : ObjName(s->var));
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

// The local whose memory block `id` is, or is in, or NULL.
[[cccc::comptime]] Obj *cb_local_of(struct CbRun *r, unsigned long id,
                                    int depth) {
    int from = r->f->origin[id];
    if (from >= 0 && r->f->slot[from].whole)
        return ObjIsLocal(r->f->slot[from].var) ? r->f->slot[from].var : 0;
    if (depth == CB_MAX_INSIDE ||
        !(from == CBT_INSIDE || (from >= 0 && r->f->slot[from].part)))
        return 0;
    CB_EACH_ID(in, r->owner[id]) {
        Obj *var = cb_local_of(r, in, depth + 1);
        if (var)
            return var;
    }
    return 0;
}

[[cccc::comptime]] bool cb_on_stack(struct CbRun *r, unsigned long id) {
    return r->f->origin[id] == CBT_STACK || cb_local_of(r, id, 0);
}

// Whether the result `id` of a call may point into block `in`, a local's
// memory or part of it.
[[cccc::comptime]] bool cb_may_fit(struct CbRun *r, unsigned long id,
                                   unsigned long in) {
    Obj *var = cb_local_of(r, in, 0);
    return !var || !r->made[id] || r->f->origin[id] != CBT_INTO ||
           cb_type_has(ObjType(var), TypeBase(NodeType(r->made[id])));
}

[[cccc::comptime]] const char *cb_local_name(Obj *var) {
    if (!var || ObjIsCompoundLiteral(var))
        return var ? "a compound literal" : "a local";
    char *text = malloc(256);
    snprintf(text, 256, "'%s'", ObjName(var));
    return text;
}

// Reports `slot`, which points to a local that has ended.
[[cccc::comptime]] void cb_report_over(struct CbRun *r, int slot, bool certain,
                                       Node *at) {
    Obj *var = 0;
    for (int pass = 0; pass < 2 && !var; pass++)
        CB_EACH_ID(id, r->slot[slot]) {
            if (!(r->object[id] & CBS_OVER))
                continue;
            if (!pass)
                var = cb_local_of(r, id, 0);
            else
                CB_EACH_ID(in, r->owner[id])
                    if (r->object[in] & CBS_OVER)
                        var = cb_local_of(r, in, 0);
            if (var)
                break;
        }
    char *text = malloc(600);
    snprintf(text, 600, "%s %s to %s, whose scope has ended", cb_name(r, slot),
             certain ? "points" : "may point", cb_local_name(var));
    cb_report(at, "%s", text);
}

#define CBU_DEREF 0 // read or written through
#define CBU_PASS  1 // handed over as it is, which null may be
#define CBU_FREE  2

// Reports the use of `slot` if every value it may have is wrong, or, in
// @borrowed code, if any is.
[[cccc::comptime]] void cb_use(struct CbRun *r, int slot, int use, Node *at) {
    unsigned long value = r->slot[slot];
    bool good = value & CBV_OTHER, freed = false, ended = false, over = false,
         null = value & CBV_NULL,
         unset = value & CBV_UNSET;
    CB_EACH_ID(id, value) {
        unsigned long s = r->object[id];
        if (s & (CBS_OURS | CBS_THEIRS))
            good = true;
        if (s & (CBS_FREED | CBS_MOVED))
            freed = true;
        if (s & CBS_ENDED)
            ended = true;
        if (s & CBS_OVER)
            over = true;
        if (s & (CBS_NULL | CBS_FRESH))
            null = true;
    }
    if (use != CBU_DEREF) {
        good = good || null;
        null = false;
    }
    if (!freed && !null && !unset && !ended && !over)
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
    } else if (over) {
        cb_report_over(r, slot, !good, at);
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
    value = cb_outer(r, value);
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

// Whether an index that varies may choose the element the place `slot` is in, as
// in a loop that frees them all.
[[cccc::comptime]] bool cb_chosen_too(struct CbRun *r, int slot) {
    struct CbSlot *s = &r->f->slot[slot];
    for (int i = 0; s->indexed && i < r->f->nplace; i++) {
        int            at = r->f->place[i];
        struct CbSlot *t  = &r->f->slot[at];
        if (at == slot || !t->indexed || t->start != s->start ||
            t->last != s->last)
            continue;
        if (t->loose_index)
            return true;
        for (int k = 0; k < r->f->nuse; k++)
            if (r->f->use[k].b == at)
                return true;
    }
    return false;
}

// `slot` was the last to hold block `id`.
[[cccc::comptime]] void cb_leak(struct CbRun *r, int slot, unsigned long id,
                                Node *at, int why) {
    unsigned long s = cb_state(r, id);
    // A placed block that a call may have freed is left to the call.
    if (!(s & (CBS_OURS | CBS_MOVED | CBS_PLACED)) ||
        (s & CBS_PLACED && s & CBS_ENDED))
        return;
    bool  certain = !(s & ~(unsigned long)(CBS_OURS | CBS_PLACED));
    Node *made    = r->made[id];
    Node *where   = at ? at : made;
    if (!certain && (r->vague[id] || !cb_strict(r, where) ||
                     (s & CBS_PLACED && cb_chosen_too(r, slot))))
        return;
    if (!where)
        where = FnBody(r->f->fn);
    const char *name = cb_name(r, slot);
    if (!r->f->slot[slot].var && !r->f->slot[slot].path) {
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

[[cccc::comptime]] void cb_lose(struct CbRun *r, int slot, Node *at);

[[cccc::comptime]] void cb_give_up(struct CbRun *r, unsigned long value) {
    value = cb_outer(r, value);
    CB_EACH_ID(id, value) {
        unsigned long s = r->object[id];
        if (s & (CBS_OURS | CBS_MOVED | CBS_PLACED))
            s = (s & ~(unsigned long)(CBS_OURS | CBS_MOVED | CBS_PLACED)) |
                CBS_GONE;
        r->object[id] = s | CBS_BLUR;
    }
}

// The place `slot` may still hold what it did, but is not followed.
[[cccc::comptime]] void cb_unplace(struct CbRun *r, int slot) {
    CB_EACH_ID(id, r->slot[slot])
        if (r->object[id] & CBS_PLACED)
            r->object[id] =
                (r->object[id] & ~(unsigned long)CBS_PLACED) | CBS_GONE;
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
    for (int i = r->tied[slot]; i; i = r->next[i - 1])
        if (r->owner[i - 1])
            r->owner[i - 1] |= CBW_LOOSE;
    if (old > CB_FLAGS && old != value)
        CB_EACH_ID(id, cb_outer(r, old)) {
            if (cb_held(r, id, -1))
                continue;
            if (r->report && why != CBL_SILENT &&
                (!s->place || r->object[id] & CBS_PLACED))
                cb_leak(r, slot, id, at, why);
            r->object[id] = CBS_NONE;
        }
    for (int i = s->places; i >= 0; i = r->f->slot[i].next)
        cb_lose(r, i, at);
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

// An owner word's flag: the index that chose this element has changed since.
#define CBW_PAST CBV_UNSET

// What an owner word says of a slot's value.
[[cccc::comptime]] unsigned long cb_as_owner(unsigned long value) {
    return value & ~(unsigned long)(CBV_NULL | CBV_UNSET);
}

[[cccc::comptime]] bool cb_loose(struct CbRun *r, struct CbSlot *s) {
    return s->index.some ||
           (s->index.var >= 0 && r->f->index[s->index.var].lost);
}

// Whether two elements of one array cannot be the same.
[[cccc::comptime]] bool cb_other_element(struct CbRun *r, unsigned long a,
                                         unsigned long b) {
    struct CbSlot  *s = &r->f->slot[r->f->origin[a]],
                   *t = &r->f->slot[r->f->origin[b]];
    struct CbIndex *x = &s->index, *y = &t->index;
    return !cb_loose(r, s) && !cb_loose(r, t) &&
           !((r->owner[a] | r->owner[b]) & CBW_PAST) && cb_differ(r, x, y);
}

// The index of the element that `id` is, or, if it is the array that `other` is
// an element of, of the first. False if nothing says which it is now.
[[cccc::comptime]] bool cb_index_of(struct CbRun *r, unsigned long id,
                                    unsigned long other,
                                    struct CbIndex *index) {
    *index = (struct CbIndex){-1};
    if (r->owner[other] == CB_ONE(id))
        return true;
    struct CbSlot *s = cb_part_of(r, id);
    if (!s || !s->element || cb_loose(r, s) || !cb_exact(r->owner[id]))
        return false;
    *index = s->index;
    return r->owner[id] == r->owner[other] || r->owner[id] == CB_ONE(other);
}

// The pointers `a` and `b` are not equal: if each is one element of the same
// array, their indexes are not either.
[[cccc::comptime]] void cb_part_elements(struct CbRun *r, unsigned long a,
                                         unsigned long b) {
    if (!r->f->nrow || !cb_exact(a) || !cb_exact(b))
        return;
    unsigned long  first = (a >> CB_ID_FIRST) - 1, second = (b >> CB_ID_FIRST) - 1;
    struct CbIndex x, y;
    if (!cb_index_of(r, first, second, &x) || !cb_index_of(r, second, first, &y))
        return;
    long gap = y.by - x.by, scale = x.var >= 0 ? x.scale : y.scale;
    int  p = cb_row(r->f, x.var), q = cb_row(r->f, y.var);
    if (p < 0 || q < 0 || p == q || !scale || gap % scale ||
        (x.var >= 0 && y.var >= 0 && x.scale != y.scale) ||
        gap / scale < -CB_FAR || gap / scale > CB_FAR)
        return;
    cb_put_gaps(r, p, q, cb_get_gaps(r, p, q) | 1UL << CB_GAP(gap / scale));
}

// Whether element `id` cannot be the first.
[[cccc::comptime]] bool cb_not_first(struct CbRun *r, unsigned long id) {
    struct CbSlot *s = &r->f->slot[r->f->origin[id]];
    struct CbIndex first = {-1, .size = s->index.size};
    return !cb_loose(r, s) && !(r->owner[id] & CBW_PAST) &&
           (s->index.var < 0 ? s->index.by != 0
                             : cb_differ(r, &s->index, &first));
}

[[cccc::comptime]] bool cb_is_element(struct CbRun *r, unsigned long id) {
    int from = r->f->origin[id];
    return from >= 0 && r->f->slot[from].element && r->f->slot[from].index.given;
}

// Whether two blocks may have been found in the same place.
[[cccc::comptime]] bool cb_may_be(struct CbRun *r, unsigned long a,
                                  unsigned long b, int depth) {
    if (a == b)
        return true;
    if (depth == CB_MAX_INSIDE)
        return true;
    // `v` is also its first element.
    if (cb_is_element(r, a) && cb_holds(r->owner[a], b))
        return !cb_not_first(r, a);
    if (cb_is_element(r, b) && cb_holds(r->owner[b], a))
        return !cb_not_first(r, b);
    int from = r->f->origin[a], other = r->f->origin[b];
    if (from < 0 || other < 0)
        return false;
    struct CbSlot *s = &r->f->slot[from], *t = &r->f->slot[other];
    if (!s->path || !t->path || s->element != t->element)
        return false;
    if (s->element) {
        if (cb_other_element(r, a, b))
            return false;
        // A row can only be what an element is the first of.
        if (s->index.size != t->index.size) {
            bool          row = s->index.size > t->index.size;
            unsigned long whole = row ? a : b, first = row ? b : a;
            CB_EACH_ID(in, cb_not_first(r, first) ? 0 : r->owner[first])
                if (cb_may_be(r, whole, in, depth + 1))
                    return true;
            return false;
        }
    } else {
        Node *x = cb_uncast(s->path), *y = cb_uncast(t->path);
        if (NodeMember(x) != NodeMember(y) &&
            TypeKind(NodeType(NodeLhs(x))) != TK_UNION)
            return false;
    }
    CB_EACH_ID(in, r->owner[a])
        CB_EACH_ID(also, r->owner[b])
            if (cb_may_be(r, in, also, depth + 1))
                return true;
    return false;
}

// Whether block `id` came from a call that was given what it may point into.
[[cccc::comptime]] bool cb_is_result(struct CbRun *r, unsigned long id) {
    return r->f->origin[id] <= CBT_INTO && r->f->origin[id] != CBT_STACK;
}

[[cccc::comptime]] bool cb_alike(Type *a, Type *b) {
    a = TypeBase(a);
    b = TypeBase(b);
    if (TypeKind(a) != TypeKind(b))
        return TypeKind(a) == TK_VOID || TypeKind(b) == TK_VOID;
    return (TypeKind(a) != TK_STRUCT && TypeKind(a) != TK_UNION) ||
           StructMemberCount(a) <= 0 || StructMemberCount(b) <= 0 ||
           StructMemberAt(a, 0) == StructMemberAt(b, 0);
}

// Whether two blocks that are no parts, read from memory or returned by calls,
// may be the same one.
[[cccc::comptime]] bool cb_same_read(struct CbRun *r, unsigned long a,
                                     unsigned long b) {
    // In a list, the next node is not the one it was read from.
    if (a == b || cb_holds(r->owner[a], b) || cb_holds(r->owner[b], a))
        return a == b;
    if (cb_part_of(r, a) || cb_part_of(r, b))
        return false;
    if (!cb_is_result(r, a) || !cb_is_result(r, b))
        return r->f->origin[a] >= 0 && r->f->origin[b] >= 0 &&
               cb_may_be(r, a, b, 0);
    if (!cb_alike(NodeType(r->made[a]), NodeType(r->made[b])))
        return false;
    CB_EACH_ID(in, r->owner[a])
        CB_EACH_ID(also, r->owner[b])
            if (cb_may_be(r, in, also, 0) || cb_same_read(r, in, also))
                return true;
    return false;
}

// The parameter that only borrows block `id`, or -1.
[[cccc::comptime]] int cb_given(struct CbRun *r, unsigned long id) {
    // What `main` was given lasts as long as the program.
    int count = r->f->main ? 0 : FnParamCount(r->f->fn);
    for (int i = 0; i < count; i++)
        if (r->f->given[i] == id)
            return cb_param_has(ObjType(r->f->fn), i, "owned") ? -1 : i;
    return -1;
}

// The first block of a kind among `id`'s owners, their owners and so on, or -1.
[[cccc::comptime]] int cb_find_owner(struct CbRun *r, unsigned long id,
                                     int kind, unsigned long value) {
    CB_EACH_ID(from, r->owner[id]) {
        if (r->seen[from] == r->search)
            continue;
        r->seen[from] = r->search;
        int origin    = r->f->origin[from];
        if (kind == CBF_ANY) {
            CB_EACH_ID(at, value)
                if (cb_same_read(r, from, at))
                    return from;
            if (r->f->npart)
                CB_EACH_ID(at, value)
                    if (cb_part_of(r, at) &&
                        !(cb_is_element(r, id) &&
                          cb_holds(r->owner[at], from)) &&
                        cb_may_be(r, from, at, 0))
                        return from;
        } else if (origin >= 0 &&
                   (kind == CBF_GLOBAL ? r->f->slot[origin].global
                                       : r->f->slot[origin].fixed))
            return from;
        int found = cb_find_owner(r, from, kind, value);
        if (found >= 0)
            return found;
    }
    return -1;
}

[[cccc::comptime]] unsigned long cb_find_lent(struct CbRun *r,
                                              unsigned long id) {
    unsigned long out = cb_given(r, id) >= 0 ? CB_ONE(id) : 0;
    CB_EACH_ID(from, r->owner[id]) {
        if (r->seen[from] == r->search)
            continue;
        r->seen[from] = r->search;
        out           = cb_union(out, cb_find_lent(r, from), 0);
    }
    return out;
}

// The borrowed parameters' blocks that `id` is one of, or may be found in.
[[cccc::comptime]] unsigned long cb_lent(struct CbRun *r, unsigned long id) {
    r->search++;
    return cb_find_lent(r, id);
}

[[cccc::comptime]] bool cb_reaches(struct CbRun *r, unsigned long id,
                                   unsigned long value) {
    if (r->f->npart && !cb_part_of(r, id))
        CB_EACH_ID(at, value)
            if (cb_part_of(r, at) && !cb_holds(r->owner[at], id) &&
                cb_may_be(r, id, at, 0))
                return true;
    r->search++;
    return cb_find_owner(r, id, CBF_ANY, value) >= 0;
}

// What a part is, going by what it is inside of.
[[cccc::comptime]] void cb_judge_part(struct CbRun *r, unsigned long id) {
    unsigned long state = r->owner[id] & CBV_OTHER ? CBS_GONE : 0;
    CB_EACH_ID(in, r->owner[id]) {
        unsigned long s = r->object[in];
        if (s & (CBS_FREED | CBS_MOVED | CBS_ENDED)) {
            r->freed[id]  = r->freed[in];
            r->handed[id] = r->handed[in];
            r->ended[id]  = r->ended[in];
        }
        state |= s & (CBS_FREED | CBS_MOVED | CBS_ENDED | CBS_OVER);
        if (s & (CBS_OURS | CBS_THEIRS) || !(s & (CBS_FREED | CBS_OVER)))
            state |= CBS_GONE;
    }
    r->object[id] = state | (r->object[id] & CBS_BLUR);
}

// Block `id` was freed, or may have been: so were the results that point into
// its own memory, or, if it was handed on, into what it owned.
[[cccc::comptime]] void cb_end_results(struct CbRun *r, unsigned long id) {
    for (int i = 0; i < r->f->nobject; i++) {
        if (!cb_is_result(r, i) || !r->object[i] || !cb_holds(r->owner[i], id))
            continue;
        if (r->f->origin[i] == CBT_INSIDE ||
            (r->f->origin[i] == CBT_SAID && r->handed[id]))
            cb_judge_part(r, i);
        else if (r->object[id] & CBS_OVER) {
            if (!cb_held(r, i, -1))
                r->object[i] = CBS_NONE;
            else if (cb_may_fit(r, i, id))
                r->object[i] |= CBS_OVER;
        } else {
            r->object[i] |= CBS_ENDED;
            r->ended[i] = r->freed[id];
        }
    }
}

// Block `id` was freed, or may have been: so were the parts in it.
[[cccc::comptime]] void cb_spread(struct CbRun *r, unsigned long id,
                                  int depth) {
    if (r->f->nresult && r->object[id] & (CBS_FREED | CBS_MOVED | CBS_OVER))
        cb_end_results(r, id);
    for (int i = 0; i < r->f->npart && depth < CB_MAX_INSIDE; i++) {
        int known = r->f->slot[r->f->part[i]].known;
        for (int part = known; part < known + 2; part++)
            if (r->object[part] && part != id && cb_holds(r->owner[part], id)) {
                unsigned long was = r->object[part];
                cb_judge_part(r, part);
                if (r->object[part] != was)
                    cb_spread(r, part, depth + 1);
            }
    }
}

// Block `id` of a part stands for another from here on: what it was joins the
// ones before it in `id + 1`.
[[cccc::comptime]] void cb_age(struct CbRun *r, int id) {
    unsigned long older = CB_ONE(id + 1);
    for (int i = 0; i < r->f->nslot + r->f->nobject; i++) {
        unsigned long *word =
            i < r->f->nslot ? &r->slot[i] : &r->owner[i - r->f->nslot];
        if (*word <= CB_FLAGS || !cb_holds(*word, id))
            continue;
        unsigned long out = *word & CB_FLAGS;
        CB_EACH_ID(at, *word)
            if (at != id)
                out = cb_union(out, CB_ONE(at), 0);
        *word = cb_union(out, older, 0);
    }
    r->owner[id + 1]  = cb_union(r->owner[id + 1], r->owner[id], 0) | CBW_PAST;
    r->object[id + 1] = r->object[id + 1] | r->object[id];
    r->freed[id + 1]  = r->freed[id];
    r->handed[id + 1] = r->handed[id];
    r->ended[id + 1]  = r->ended[id];
}

[[cccc::comptime]] void cb_do_part(struct CbRun *r, struct CbStep *s) {
    struct CbSlot *part = &r->f->slot[s->a];
    unsigned long  in   = cb_as_owner(r->slot[s->b]);
    int            id   = part->known;
    if (in <= CB_FLAGS) {
        r->slot[s->a] = CBV_OTHER;
        return;
    }
    if (r->object[id] &&
        (r->owner[id] != in || (part->element && cb_loose(r, part)))) {
        cb_age(r, id);
        // It may be inside what it was itself.
        in = cb_as_owner(r->slot[s->b]);
    }
    r->owner[id] = in;
    cb_judge_part(r, id);
    r->slot[s->a] = CB_ONE(id);
}

[[cccc::comptime]] bool cb_lost_index(struct CbRun *r, int slot) {
    for (int i = 0; i < r->f->nuse; i++)
        if (r->f->use[i].b == slot && r->f->index[r->f->use[i].a].lost)
            return true;
    return false;
}

// Index variable `var` changes: `v[i]` is another element now.
[[cccc::comptime]] void cb_reindex(struct CbRun *r, int var, Node *at) {
    if (!r->f->index[var].used)
        return;
    for (int i = 0; i < r->f->nuse; i++) {
        if (r->f->use[i].a != var)
            continue;
        int            slot = r->f->use[i].b;
        struct CbSlot *s    = &r->f->slot[slot];
        if (s->element && s->index.var == var)
            for (int id = s->known; id < s->known + 2; id++)
                if (r->object[id])
                    r->owner[id] |= CBW_PAST;
        if (s->place)
            cb_lose(r, slot, at);
    }
}

// Whether what owns block `id` may free it: it is in an @owned place.
[[cccc::comptime]] bool cb_ends(struct CbRun *r, unsigned long id) {
    int from = r->f->origin[id];
    return (from < 0 || r->f->slot[from].owned) &&
           cb_state(r, id) & ~(unsigned long)(CBS_NONE | CBS_NULL);
}

[[cccc::comptime]] void cb_end(struct CbRun *r, unsigned long id, Node *at) {
    r->object[id] |= CBS_ENDED;
    r->ended[id] = at;
    cb_spread(r, id, 0);
}

[[cccc::comptime]] void cb_change(struct CbRun *r, struct CbStep *s) {
    unsigned long value = r->slot[s->a], stays = cb_outer(r, value);
    if (value <= CB_FLAGS)
        return;
    for (int id = 0; id < r->f->nobject; id++) {
        // A list walked in a loop holds nodes that own each other: what is
        // passed itself stays, and so does what it is inside of.
        if (r->owner[id] <= CB_FLAGS || cb_holds(stays, id) ||
            cb_part_of(r, id) || !cb_ends(r, id) || !cb_reaches(r, id, value))
            continue;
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
        if (cb_part_of(r, id) || !cb_ends(r, id))
            continue;
        int from = r->f->origin[id];
        r->search++;
        if ((from >= 0 && r->f->slot[from].global) ||
            cb_find_owner(r, id, CBF_GLOBAL, 0) >= 0)
            cb_end(r, id, at);
    }
}

// Whether block `id` is in, or may be freed with, an object in `value`.
[[cccc::comptime]] bool cb_meets(struct CbRun *r, unsigned long id,
                                 unsigned long value) {
    if (!cb_part_of(r, id))
        return cb_ends(r, id) && cb_reaches(r, id, value);
    CB_EACH_ID(at, value) {
        if (cb_may_be(r, id, at, 0))
            return true;
        // `f(v, v + 1)` passes two objects.
        if (cb_is_element(r, id) && cb_holds(r->owner[id], at) &&
            cb_not_first(r, id))
            return false;
    }
    return cb_reaches(r, id, value);
}

[[cccc::comptime]] void cb_overlap(struct CbRun *r, struct CbStep *s) {
    if (!r->report || !cb_strict(r, s->at))
        return;
    unsigned long a = r->slot[s->a], b = r->slot[s->b];
    bool          meet = false;
    CB_EACH_ID(id, a) {
        CB_EACH_ID(at, b)
            meet = meet || cb_same_read(r, id, at);
        meet = meet || (s->c & CBC_SECOND && cb_meets(r, id, b));
    }
    if (s->c & CBC_FIRST)
        CB_EACH_ID(id, b)
            meet = meet || cb_meets(r, id, a);
    if (!meet)
        return;
    char *text = malloc(64);
    snprintf(text, 64, "arguments %d and %d", CBC_FIRST_ARG(s->c) + 1,
             CBC_SECOND_ARG(s->c) + 1);
    cb_report(s->at, "%s reach the same owner, and this call may change it",
              text);
}

// Block `id` is freed: a pointer read from what may be the same place ends.
[[cccc::comptime]] void cb_end_twins(struct CbRun *r, unsigned long id,
                                     Node *at) {
    int from = r->f->origin[id];
    if (from < 0 || !r->f->slot[from].path || r->owner[id] <= CB_FLAGS)
        return;
    for (int i = 0; i < r->f->nplace; i++) {
        struct CbSlot *s = &r->f->slot[r->f->place[i]];
        for (int twin = s->known; s->owned && twin < s->known + 2; twin++)
            // In a list, the next node is not the one it was read from.
            if (twin != id && r->owner[twin] > CB_FLAGS && cb_ends(r, twin) &&
                !cb_holds(r->owner[twin], id) &&
                !cb_holds(r->owner[id], twin) &&
                cb_may_be(r, id, twin, 0))
                cb_end(r, twin, at);
    }
}

// The slot of the pointer that leads to the place `slot`, or of the struct it is
// in, or -1.
[[cccc::comptime]] int cb_container(struct CbRun *r, int slot) {
    do
        slot = r->f->slot[slot].base;
    while (slot >= 0 && r->f->slot[slot].part);
    return slot;
}

// The one block that is all `value` may be but null, or -1.
[[cccc::comptime]] int cb_only(unsigned long value) {
    value &= ~(unsigned long)CBV_NULL;
    return cb_exact(value) ? (int)(value >> CB_ID_FIRST) - 1 : -1;
}

// The block that holds the place `slot`, if this function has the only pointer
// to it, or -1.
[[cccc::comptime]] int cb_private(struct CbRun *r, int slot) {
    int in = cb_container(r, slot);
    int id = in < 0 || r->f->slot[in].whole ? -1 : cb_only(r->slot[in]);
    if (id < 0 || r->f->slot[slot].overlaps || r->f->slot[slot].taken)
        return -1;
    unsigned long s = cb_state(r, id) & ~(unsigned long)(CBS_NONE | CBS_NULL);
    // An @owned parameter may be known elsewhere for all plain code says.
    if (!r->made[id] && !r->f->proves)
        return -1;
    if (r->f->slot[in].place)
        return s == CBS_PLACED && cb_private(r, in) >= 0 ? id : -1;
    return s && !(s & ~(unsigned long)CBS_OURS) ? id : -1;
}

// Whether the place `by` is not in the same struct as the place `slot`, since
// only this function knows that one.
[[cccc::comptime]] bool cb_elsewhere(struct CbRun *r, int slot, int by) {
    int id = cb_private(r, slot), in = cb_container(r, by);
    if (id < 0 || in < 0 || r->slot[in] & CBV_OTHER)
        return false;
    CB_EACH_ID(at, r->slot[in])
        if (at == id || (r->f->origin[at] == CBT_INTO && !r->f->proves) ||
            cb_reaches(r, at, CB_ONE(id)))
            return false;
    return true;
}

// Whether a call that was given `r->changed` cannot change the place `slot`.
[[cccc::comptime]] bool cb_kept_private(struct CbRun *r, int slot) {
    if (!r->f->slot[slot].owned)
        return false;
    for (int at = slot; at >= 0; at = r->f->slot[at].base) {
        if (r->f->slot[at].place && cb_private(r, at) < 0)
            return false;
        // Of a struct that a part was given of, the rest stays.
        CB_EACH_ID(id, at == slot ? 0 : r->slot[at])
            CB_EACH_ID(to, r->changed)
                if (id == to || (cb_part_of(r, id) && cb_part_of(r, to) &&
                                 cb_may_be(r, id, to, 0)))
                    return false;
    }
    return true;
}

// Something becomes of block `id`, read from a place that may go by other
// names: what they hold may be the same.
[[cccc::comptime]] void cb_doubt(struct CbRun *r, unsigned long id) {
    int from = r->f->origin[id];
    if (from < 0 || !r->f->slot[from].place)
        return;
    for (int i = 0; i < r->f->nplace; i++) {
        int            slot = r->f->place[i];
        struct CbSlot *s    = &r->f->slot[slot];
        if (slot != from && !s->own && r->slot[slot] > CB_FLAGS &&
            (!r->f->slot[from].last || s->last == r->f->slot[from].last) &&
            !cb_elsewhere(r, slot, from))
            cb_unplace(r, slot);
    }
}

// Whether a variable, or a value in use, holds block `id`.
[[cccc::comptime]] bool cb_in_hand(struct CbRun *r, unsigned long id) {
    for (int i = 0; i < r->f->nslot; i++) {
        struct CbSlot *s = &r->f->slot[i];
        if (r->slot[i] > CB_FLAGS && !s->place && !s->part && !s->shadow &&
            !s->whole && cb_holds(r->slot[i], id))
            return true;
    }
    return false;
}

// Whether another place names the same member of block `from` as `slot`.
[[cccc::comptime]] bool cb_named_twice(struct CbRun *r, int slot,
                                       unsigned long from) {
    for (int i = 0; i < r->f->nplace; i++) {
        int at = r->f->place[i], in = r->f->slot[at].base;
        if (at != slot && r->f->slot[at].last == r->f->slot[slot].last &&
            in >= 0 && cb_holds(r->slot[in], from))
            return true;
    }
    return false;
}

// Block `whole` is freed, and what the @owned members in its part `from` hold
// is not. What a variable holds as well is that variable's from here on.
[[cccc::comptime]] void cb_free_members(struct CbRun *r, unsigned long whole,
                                        unsigned long from, struct CbStep *s) {
    // Of memory that came from an allocator, only what was stored is known.
    Node *made   = r->made[whole];
    bool  strict = cb_strict(r, s->at);
    bool  full   = strict && !(r->object[whole] & CBS_BLUR) &&
                !(r->object[from] & CBS_BLUR) &&
                cb_state(r, whole) & CBS_OURS &&
                !(made && NodeKind(made) == NK_FUNCALL &&
                  cb_libc(cb_callee(made)));
    for (int i = 0; i < r->f->nplace; i++) {
        int            slot = r->f->place[i];
        struct CbSlot *m    = &r->f->slot[slot];
        if (!m->owned || m->overlaps || m->base < 0 ||
            cb_only(r->slot[m->base]) != (int)from)
            continue;
        CB_EACH_ID(id, r->slot[slot]) {
            unsigned long state  = r->object[id];
            bool          placed = state & CBS_PLACED;
            if (state & (CBS_ENDED | CBS_BLUR) || id == whole ||
                !(placed || (full && state & CBS_GONE)))
                continue;
            if (cb_in_hand(r, id)) {
                r->object[id] = (state & ~(unsigned long)CBS_THEIRS) | CBS_LIVE;
                // `for (; n; n = next)` ends with both null, which is not seen.
                r->vague[id] = r->vague[id] || !placed;
                r->slot[slot] = CBV_OTHER;
                continue;
            }
            bool certain = state == CBS_PLACED;
            if (cb_held(r, id, slot) || !(certain || strict) ||
                (!placed && cb_named_twice(r, slot, from)))
                continue;
            r->object[id] = CBS_NONE;
            if (!r->report || !cb_first(r, slot, r->slot[slot]))
                continue;
            if (r->made[id])
                MacroNoteAt(r->made[id], "allocated");
            char *text = malloc(600);
            snprintf(text, 600, "%s %s freed before %s, which owns it",
                     cb_name(r, slot), certain ? "is not" : "may not be",
                     cb_name(r, s->a));
            cb_report(s->at, "%s", text);
        }
    }
    for (int i = 0; i < r->f->npart; i++) {
        int id = r->f->slot[r->f->part[i]].known;
        if (id != from && r->owner[id] == CB_ONE(from) && !cb_is_element(r, id))
            cb_free_members(r, whole, id, s);
    }
}

// Reports the @owned member `slot` of a struct that is handed on as step `s`
// says, if the member was freed: whoever takes the struct frees it again.
[[cccc::comptime]] void cb_check_member(struct CbRun *r, int slot,
                                        struct CbStep *s) {
    unsigned long value = r->slot[slot];
    bool          freed = false, good = value & CB_FLAGS;
    if (!r->report || s->b != CBR_HAND || r->f->slot[slot].overlaps)
        return;
    CB_EACH_ID(id, value) {
        freed = freed || r->object[id] & CBS_FREED;
        good  = good || cb_state(r, id) &
                           ~(unsigned long)(CBS_FREED | CBS_ENDED | CBS_NONE);
    }
    if (!freed || (good && !cb_strict(r, s->at)) || !cb_first(r, slot, value))
        return;
    bool handed = cb_note_freed(r, value);
    char *text  = malloc(600);
    snprintf(text, 600, "%s %s %s, but is handed on%s with %s",
             cb_name(r, slot), good ? "may have been" : "was",
             handed ? "handed on" : "freed", handed ? " again" : "",
             cb_name(r, s->a));
    cb_report(s->at, "%s", text);
}

// Handing on block `from` hands on what its @owned members hold.
[[cccc::comptime]] void cb_hand_members(struct CbRun *r, unsigned long from,
                                        struct CbStep *step) {
    Node *at = step->at;
    for (int i = 0; i < r->f->nplace; i++) {
        struct CbSlot *s     = &r->f->slot[r->f->place[i]];
        unsigned long  value = r->slot[r->f->place[i]];
        if (!s->owned || s->base < 0 || r->slot[s->base] != CB_ONE(from))
            continue;
        cb_check_member(r, r->f->place[i], step);
        if (!cb_exact(value))
            continue;
        unsigned long id = (value >> CB_ID_FIRST) - 1;
        unsigned long was = cb_state(r, id) & ~(unsigned long)CBS_ENDED;
        if (id == from || (was != CBS_GONE && was != CBS_PLACED))
            continue;
        r->object[id] = CBS_FREED;
        r->freed[id]  = at;
        r->handed[id] = true;
        cb_spread(r, id, 0);
        cb_hand_members(r, id, step);
    }
    for (int i = 0; i < r->f->npart; i++) {
        int id = r->f->slot[r->f->part[i]].known;
        if (id != from && r->owner[id] == CB_ONE(from) &&
            !cb_is_element(r, id))
            cb_hand_members(r, id, step);
    }
}

// Whether block `id` is a struct's own memory, or in one.
[[cccc::comptime]] bool cb_is_whole(struct CbRun *r, unsigned long id) {
    int from = r->f->origin[id];
    return from >= 0 && (r->f->slot[from].whole || r->f->slot[from].part);
}

// Whether block `id` belongs to someone who may not be the one freeing it.
[[cccc::comptime]] bool cb_not_owned(struct CbRun *r, unsigned long id) {
    int from = r->f->origin[id];
    return r->object[id] & CBS_GONE && !r->vague[id] &&
           !(from >= 0 && r->f->slot[from].owned);
}

// Whether another slot than `but` holds block `id`, or a pointer into it that is
// not sure to point into what `but` holds.
[[cccc::comptime]] bool cb_known(struct CbRun *r, unsigned long id, int but) {
    if (cb_held(r, id, but))
        return true;
    for (int i = 0; i < r->f->nobject; i++) {
        if (!r->object[i] || !(cb_is_result(r, i) || cb_part_of(r, i)) ||
            !cb_holds(r->owner[i], id))
            continue;
        // Two choices between the same blocks need not agree.
        unsigned long only = cb_as_owner(r->slot[but]);
        bool          one  = only > CB_FLAGS && !(only & CBV_OTHER) &&
                   !(only & (only - 1)) && cb_as_owner(r->owner[i]) == only;
        bool sure = one || (r->with[i] == but + 1 && !(r->owner[i] & CBW_LOOSE));
        if (!sure && cb_held(r, i, but))
            return true;
    }
    return false;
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
        unsigned long now = cb_state(r, id);
        if (!(now & ~(unsigned long)(CBS_NONE | CBS_NULL)))
            continue;
        if (exact && s->b)
            cb_hand_members(r, id, s);
        if (!s->b && cb_only(*slot) >= 0 && !cb_is_whole(r, id))
            cb_free_members(r, id, id, s);
        cb_doubt(r, id);
        cb_end_twins(r, id, s->at);
        if (cb_is_whole(r, id))
            continue;
        r->object[id] = exact || !cb_known(r, id, s->a)
                            ? (now & CBS_NONE) | CBS_FREED
                            : now | CBS_FREED;
        r->freed[id]  = s->at;
        r->handed[id] = s->b != CBR_FREE;
        cb_spread(r, id, 0);
    }
    // Freeing null does nothing, but doing it again is wrong for every other
    // value it had.
    if (*slot & ~(unsigned long)(CBV_NULL | CBV_UNSET))
        *slot &= ~(unsigned long)CBV_NULL;
    if (*slot & CBV_OTHER && !r->f->slot[s->a].lost) {
        cb_renew(r, s->c);
        r->object[s->c] = CBS_FREED;
        r->freed[s->c]  = s->at;
        r->handed[s->c] = s->b != CBR_FREE;
        *slot = cb_union(*slot & ~(unsigned long)CBV_OTHER, CB_ONE(s->c),
                         r->object);
    }
}

[[cccc::comptime]] void cb_null(struct CbRun *r, int slot) {
    unsigned long value = r->slot[slot];
    bool          exact = cb_exact(value), can = value & CB_FLAGS;
    CB_EACH_ID(id, value)
        if (cb_state(r, id) & ~(unsigned long)(CBS_LIVE | CBS_NONE) &&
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
    // Nothing is owned through a null pointer.
    for (int i = 0; i < r->f->nplace; i++) {
        int at = r->f->place[i];
        if (!r->f->slot[at].owned || cb_container(r, at) != slot)
            continue;
        cb_lose(r, at, 0);
        r->slot[at] = CBV_NULL;
    }
}

[[cccc::comptime]] void cb_not_null(struct CbRun *r, int slot) {
    unsigned long value = r->slot[slot] & ~(unsigned long)CBV_NULL;
    unsigned long out   = value & CB_FLAGS;
    int           shift = CB_ID_FIRST;
    CB_EACH_ID(id, value)
        if (cb_state(r, id) & ~(unsigned long)(CBS_NONE | CBS_NULL)) {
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

// In @borrowed code, reports an argument that this call may keep.
[[cccc::comptime]] void cb_check_pass(struct CbRun *r, int slot, Node *at) {
    const char *text = "nothing says whether this call keeps %s; declare it in "
                       "@borrowed code, or the parameter @noescape or @owned";
    unsigned long value = r->slot[slot];
    cb_untold(r, slot, value, at, text);
    if (!r->report || !cb_strict(r, at))
        return;
    CB_EACH_ID(id, cb_outer(r, value))
        if (r->object[id] & (CBS_OURS | CBS_MOVED))
            return;
    CB_EACH_ID(id, value)
        if (cb_on_stack(r, id) || cb_lent(r, id)) {
            cb_report(at, text, cb_name(r, slot));
            return;
        }
}

// Whether an @owned member found in block `in` holds block `id`: `in` owns it
// for that, and not because it points there.
[[cccc::comptime]] bool cb_stored_in(struct CbRun *r, unsigned long id,
                                     unsigned long in) {
    for (int i = 0; i < r->f->nplace; i++) {
        struct CbSlot *s = &r->f->slot[r->f->place[i]];
        if (s->owned && s->base >= 0 && cb_holds(r->slot[r->f->place[i]], id) &&
            cb_holds(cb_as_owner(r->slot[s->base]), in))
            return true;
    }
    return false;
}

// Reports a result that points to a local.
[[cccc::comptime]] void cb_check_local(struct CbRun *r, int slot, Node *at) {
    unsigned long value = r->slot[slot];
    bool          certain = !(value & CB_FLAGS), local = false;
    Obj          *var = 0;
    CB_EACH_ID(id, value) {
        if (cb_on_stack(r, id) && !(r->object[id] & CBS_OVER)) {
            local = true;
            var   = var ? var : cb_local_of(r, id, 0);
            continue;
        }
        certain = false;
        if (cb_is_result(r, id))
            CB_EACH_ID(in, r->owner[id])
                if (cb_on_stack(r, in) && cb_may_fit(r, id, in) &&
                    !cb_stored_in(r, id, in)) {
                    local = true;
                    var   = var ? var : cb_local_of(r, in, 0);
                }
    }
    if (!local || (!certain && !cb_strict(r, at)))
        return;
    cb_report(at,
              certain ? "this returns the address of %s, which ends here"
                      : "this may return the address of %s, which ends here",
              cb_local_name(var));
}

// What the place `slot` holds is not known from here on.
[[cccc::comptime]] void cb_lose(struct CbRun *r, int slot, Node *at) {
    if (r->slot[slot] == CBV_OTHER)
        return;
    cb_unplace(r, slot);
    cb_set(r, slot, CBV_OTHER, at, CBL_SILENT);
}

// Whether the place `slot` is reached through what the place `by` holds.
[[cccc::comptime]] bool cb_through(struct CbRun *r, int slot, int by) {
    for (slot = r->f->slot[slot].base; slot >= 0; slot = r->f->slot[slot].base)
        if (slot == by)
            return true;
    return false;
}

// Whether the place `slot` still holds what this call took, or may have freed: it
// was given another name of that, and not what the place is in.
[[cccc::comptime]] bool cb_outside(struct CbRun *r, int slot, Node *at) {
    struct CbSlot *s = &r->f->slot[slot];
    unsigned long  value = r->slot[slot];
    if (r->changed <= CB_FLAGS || value <= CB_FLAGS || value & CBV_OTHER ||
        s->base < 0 || s->global || s->loose_index || !ObjIsLocal(s->start))
        return false;
    CB_EACH_ID(id, value)
        if (!(r->object[id] & CBS_ENDED && r->ended[id] == at) &&
            !(r->object[id] & CBS_FREED && r->handed[id] && r->freed[id] == at))
            return false;
    unsigned long in = r->slot[s->base];
    if (!cb_exact(in))
        return false;
    CB_EACH_ID(id, in) {
        if (r->changed & CBV_OTHER || cb_reaches(r, id, r->changed))
            return false;
        CB_EACH_ID(to, r->changed)
            if (cb_same_read(r, id, to) || cb_may_be(r, id, to, 0))
                return false;
        for (int i = 0; i < r->f->nplace; i++)
            if (cb_holds(r->slot[r->f->place[i]], id))
                return false;
    }
    return true;
}

// Result `s->c` may point into what `s->b` holds, which `s->a` held as well.
[[cccc::comptime]] void cb_do_tie(struct CbRun *r, struct CbStep *s) {
    unsigned long into = r->slot[s->b], *owner = &r->owner[s->c];
    int           slot = s->a;
    if (cb_as_owner(*owner) || r->f->slot[slot].lost || r->slot[slot] != into)
        *owner |= CBW_LOOSE;
    else if (!r->with[s->c]) {
        for (int i = s->c; i <= s->c + 1; i++) {
            r->with[i]    = slot + 1;
            r->next[i]    = r->tied[slot];
            r->tied[slot] = i + 1;
        }
    }
    *owner = cb_union(*owner, cb_as_owner(into), 0);
}

// Whether a store to the place `by` leaves what the place `slot` holds alone:
// another member is stored to than those that lead there.
[[cccc::comptime]] bool cb_spared(struct CbRun *r, int slot, int by) {
    struct CbSlot *s = &r->f->slot[slot];
    if (by < 0 || !r->f->slot[by].nvia || !s->nvia)
        return false;
    for (int i = 0; i < s->nvia; i++)
        if (s->via[i] == r->f->slot[by].via[0])
            return false;
    return true;
}

#define CB_MAX_STEPS 12

// The members and elements that lead to the lvalue `n`, itself first, from the
// variable or the pointer `*base`. -1 if there is more to it.
[[cccc::comptime]] int cb_steps(struct CbRun *r, Node *n, Node **step,
                                Node **base) {
    for (int count = 0;;) {
        n        = cb_uncast(n);
        int kind = NodeKind(n);
        *base    = n;
        if (kind == NK_VAR)
            return count;
        if ((kind != NK_MEMBER && kind != NK_DEREF) || count == CB_MAX_STEPS)
            return -1;
        step[count++] = n;
        struct CbIndex index;
        n = kind == NK_MEMBER ? NodeLhs(n)
                              : cb_element(r->f, NodeLhs(n), &index);
        *base = n;
        if (kind == NK_DEREF && !cb_is_array(NodeType(n)))
            return count;
    }
}

// Whether the lvalues `a` and `b` are different parts of the same memory.
[[cccc::comptime]] bool cb_disjoint(struct CbRun *r, Node *a, Node *b) {
    Node *left[CB_MAX_STEPS], *right[CB_MAX_STEPS], *from, *also;
    int   i = cb_steps(r, a, left, &from), k = cb_steps(r, b, right, &also);
    if (i < 0 || k < 0 || !cb_same_place(r->f, from, also))
        return false;
    while (i-- > 0 && k-- > 0) {
        Node *x = left[i], *y = right[k];
        if (NodeKind(x) != NodeKind(y))
            return false;
        if (NodeKind(x) == NK_MEMBER) {
            if (NodeMember(x) != NodeMember(y))
                return TypeKind(NodeType(NodeLhs(x))) == TK_STRUCT;
            continue;
        }
        struct CbIndex p, q;
        cb_element(r->f, NodeLhs(x), &p);
        cb_element(r->f, NodeLhs(y), &q);
        if (p.some || q.some || (p.var >= 0 && r->f->index[p.var].lost) ||
            (q.var >= 0 && r->f->index[q.var].lost))
            return false;
        if (cb_differ(r, &p, &q))
            return true;
        if (!cb_same_index(&p, &q) || p.size != q.size)
            return false;
    }
    return false;
}

// Whether a store to the place `by` leaves the place `slot` alone, as it goes to
// another element, and all the pointers that lead there.
[[cccc::comptime]] bool cb_beside(struct CbRun *r, int slot, int by) {
    struct CbSlot *s = &r->f->slot[slot], *t = by < 0 ? 0 : &r->f->slot[by];
    if (!t || !s->path || !t->path || !s->indexed || !t->indexed ||
        s->overlaps || t->overlaps || s->start != t->start)
        return false;
    for (Node *n = s->path, *base, *step[CB_MAX_STEPS];; n = base) {
        n = cb_uncast(n);
        if (NodeKind(n) == NK_VAR) {
            Obj *var  = NodeVarObj(n);
            int  held = cb_is_array(ObjType(var)) || cb_is_struct(ObjType(var))
                            ? -1
                            : cb_variable(r->f, var);
            return held < 0 ? !cb_is_pointer(ObjType(var))
                            : ObjIsLocal(var) && !r->f->slot[held].lost;
        }
        if (!cb_disjoint(r, n, t->path)) {
            Member *x = cb_last(n);
            if (!x || !t->last || x == t->last)
                return false;
        }
        if (cb_steps(r, n, step, &base) < 0)
            return false;
    }
}

// Every place may have changed: by a store to the place `by`, if any.
[[cccc::comptime]] void cb_lose_all(struct CbRun *r, int by, bool libc,
                                    Node *at) {
    if (by >= 0 && r->f->slot[by].own) {
        for (int i = r->f->nplace - 1; i >= 0; i--)
            if (cb_through(r, r->f->place[i], by))
                cb_lose(r, r->f->place[i], at);
        return;
    }
    for (int i = 0; i < r->f->nplace; i++) {
        int slot = r->f->place[i];
        // What is set right after this is told of what it held.
        if (slot == by || r->f->slot[slot].own || r->slot[slot] == CBV_OTHER ||
            cb_spared(r, slot, by) || cb_beside(r, slot, by) ||
            cb_outside(r, slot, at) ||
            (by >= 0 ? cb_elsewhere(r, slot, by)
                     : !libc && cb_kept_private(r, slot)))
            continue;
        cb_lose(r, slot, at);
    }
    r->changed = 0;
}

// The struct `s->at` is stored as a whole.
[[cccc::comptime]] void cb_wipe(struct CbRun *r, struct CbStep *s) {
    bool own = s->b && s->a >= 0 && !r->f->local[s->a].out;
    if (!own)
        cb_lose_all(r, -1, true, s->at);
    if (s->a < 0)
        return;
    for (int i = r->f->local[s->a].places; i >= 0; i = r->f->slot[i].beside)
        for (Node *n = r->f->slot[i].path;;) {
            n        = cb_uncast(n);
            int kind = NodeKind(n);
            if (cb_same_place(r->f, n, s->at)) {
                cb_lose(r, i, s->at);
                break;
            }
            struct CbIndex index;
            if (kind == NK_VAR)
                break;
            n = kind == NK_MEMBER
                    ? NodeLhs(n)
                    : cb_element(r->f, kind == NK_DEREF ? NodeLhs(n) : n, &index);
        }
}

// Local `number` holds nothing that is known, or, if `zero`, only null.
[[cccc::comptime]] void cb_clear(struct CbRun *r, int number, bool zero,
                                 Node *at) {
    for (int i = r->f->local[number].places; i >= 0; i = r->f->slot[i].beside) {
        cb_lose(r, i, at);
        if (zero && r->f->slot[i].own)
            r->slot[i] = CBV_NULL;
    }
}

// Local `number` is declared: what still points to it from before, as in a
// loop, points to the one that ended.
[[cccc::comptime]] void cb_do_begin(struct CbRun *r, int number) {
    int slot = r->f->local[number].slot;
    cb_clear(r, number, false, 0);
    if (slot < 0)
        return;
    int id = r->f->slot[slot].known;
    if (r->object[id] & CBS_OVER) {
        // What was stored in the one before that is gone with it.
        for (int i = 0; r->f->nshadow && i < r->f->nslot; i++) {
            if (!r->f->slot[i].home || !cb_holds(r->slot[i], id + 1))
                continue;
            unsigned long out = r->slot[i] & CB_FLAGS;
            CB_EACH_ID(at, r->slot[i])
                if (at != id + 1)
                    out = cb_union(out, CB_ONE(at), 0);
            r->slot[i] = out ? out : CBV_UNSET;
        }
        cb_renew(r, id);
    }
    r->object[id] = CBS_GONE;
    r->slot[slot] = CB_ONE(id);
}

// Whether block `id` may be there after the function: it is not gone, and not a
// local.
[[cccc::comptime]] bool cb_stays(struct CbRun *r, unsigned long id) {
    return r->object[id] & (CBS_OURS | CBS_THEIRS | CBS_MOVED) &&
           !cb_on_stack(r, id);
}

// The same for what a pointer was stored in.
[[cccc::comptime]] bool cb_outlasts(struct CbRun *r, unsigned long in) {
    if (in & CBV_OTHER)
        return true;
    CB_EACH_ID(to, in)
        if (cb_stays(r, to))
            return true;
    return false;
}

// A parameter that lent block `id`, now stored in `in`, or -1. In the object it
// came from it lasts as long as it did.
[[cccc::comptime]] int cb_kept_from(struct CbRun *r, unsigned long id,
                                    unsigned long in) {
    CB_EACH_ID(lent, cb_lent(r, id)) {
        if (in & CBV_OTHER)
            return cb_given(r, lent);
        CB_EACH_ID(to, in)
            if (cb_stays(r, to) && !cb_holds(cb_lent(r, to), lent))
                return cb_given(r, lent);
    }
    return -1;
}

// The function ends: reports the borrowed pointers it has stored.
[[cccc::comptime]] void cb_do_kept(struct CbRun *r) {
    for (int i = 0; i < r->f->nslot; i++) {
        if (!r->f->slot[i].shadow)
            continue;
        unsigned long stored = r->slot[i], in = r->slot[i + 1];
        Node         *at = r->kept[i++];
        if (r->told[i] || !cb_outlasts(r, in))
            continue;
        CB_EACH_ID(id, stored) {
            int param = cb_kept_from(r, id, in);
            if (param < 0 ||
                !(cb_strict(r, at) ||
                  cb_param_has(ObjType(r->f->fn), param, "noescape")))
                continue;
            r->told[i] = true;
            char *text = malloc(600);
            snprintf(text, 600, "%s'%s'",
                     cb_given(r, id) < 0 ? "a pointer from " : "",
                     ObjName(FnParamAt(r->f->fn, param)));
            cb_report(at, "this keeps %s after the call, which only borrows it",
                      text);
            break;
        }
    }
}

// The scope of local `number` ends.
[[cccc::comptime]] void cb_do_over(struct CbRun *r, int number, Node *at) {
    int slot = r->f->local[number].slot;
    for (int i = r->f->local[number].places; i >= 0; i = r->f->slot[i].beside)
        if (r->f->slot[i].own && r->f->slot[i].owned && !r->f->slot[i].overlaps)
            // A compound literal is made to be copied, or passed by value.
            cb_set(r, i, CBV_UNSET, at,
                   ObjIsCompoundLiteral(r->f->local[number].var) ? CBL_SILENT
                                                                 : CBL_SCOPE);
    if (slot < 0)
        return;
    unsigned long id = r->f->slot[slot].known;
    r->object[id]    = CBS_OVER;
    cb_spread(r, id, 0);
    for (int i = 0; r->report && r->f->nshadow && i < r->f->nslot; i++) {
        if (!r->f->slot[i].shadow)
            continue;
        unsigned long stored = r->slot[i], in = r->slot[i + 1];
        Node         *by = r->kept[i++];
        if (!cb_holds(cb_outer(r, stored), id) || r->told[i] ||
            !cb_strict(r, by) || !cb_outlasts(r, in))
            continue;
        r->told[i] = true;
        cb_report(by,
                  "this keeps the address of %s, whose scope ends before it is "
                  "set again",
                  cb_local_name(r->f->local[number].var));
    }
}

// Whether block `id` is a borrowed parameter, or a call was given one to make
// it, and not one that was read from memory.
[[cccc::comptime]] bool cb_is_lent(struct CbRun *r, unsigned long id,
                                   int depth) {
    if (cb_given(r, id) >= 0)
        return true;
    if (depth < CB_MAX_INSIDE && (cb_is_result(r, id) || cb_part_of(r, id)))
        CB_EACH_ID(in, r->owner[id])
            if (cb_is_lent(r, in, depth + 1))
                return true;
    return false;
}

[[cccc::comptime]] void cb_do_keep(struct CbRun *r, struct CbStep *s) {
    unsigned long value = s->b >= 0 ? r->slot[s->b] : 0, out = 0;
    CB_EACH_ID(id, value)
        if (cb_on_stack(r, id) ||
            (s->op == CBO_KEEP ? cb_lent(r, id) != 0 : cb_is_lent(r, id, 0)))
            out = cb_union(out, CB_ONE(id), 0);
    r->slot[s->a]     = out ? out : CBV_OTHER;
    r->slot[s->a + 1] = s->c >= 0 ? r->slot[s->c] : CBV_OTHER;
    r->kept[s->a]     = s->at;
}

// In @borrowed code, `@from` has to name every parameter a result points into.
[[cccc::comptime]] void cb_check_from(struct CbRun *r, int slot, Node *at) {
    Type *result = TypeReturnType(ObjType(r->f->fn));
    if (cb_from_count(result, r->f->fn) < 0 || ParamHasAttr(result, "owned") ||
        !cb_strict(r, at))
        return;
    for (int i = 0; i < FnParamCount(r->f->fn); i++) {
        int given = r->f->given[i];
        if (given < 0 || cb_says_from(result, r->f->fn, i))
            continue;
        CB_EACH_ID(id, r->slot[slot])
            if (id == given || cb_reaches(r, id, CB_ONE(given))) {
                cb_report(at,
                          "this may point into '%s', which @from does not name",
                          ObjName(FnParamAt(r->f->fn, i)));
                return;
            }
    }
}

// The place `slot` is about to be set: what it held is not found there, but
// may be elsewhere.
[[cccc::comptime]] void cb_disown(struct CbRun *r, int slot) {
    int           base = r->f->slot[slot].base;
    unsigned long in   = base >= 0 ? r->slot[base] : CBV_OTHER;
    // Nothing owns what a struct without @owned members holds.
    if (base < 0 && r->f->slot[slot].own)
        return;
    CB_EACH_ID(id, r->slot[slot]) {
        unsigned long out = 0;
        if (cb_exact(in))
            CB_EACH_ID(from, r->owner[id])
                if (!cb_holds(in, from))
                    out = cb_union(out, CB_ONE(from), 0);
        r->owner[id] = out;
    }
}

// Whether nothing but the place `slot` tells block `id` from one that is found
// there now: it was only read on some of the paths to here.
[[cccc::comptime]] bool cb_unnoticed(struct CbRun *r, int slot,
                                     unsigned long id) {
    if (r->slot[slot] != (CB_ONE(id) | CBV_OTHER) || r->f->origin[id] != slot ||
        (cb_state(r, id) & ~(unsigned long)CBS_NONE) != CBS_GONE)
        return false;
    return !cb_known(r, id, slot);
}

// Nothing says from here on what the structs in `value` own.
[[cccc::comptime]] void cb_blur(struct CbRun *r, unsigned long value) {
    CB_EACH_ID(id, value)
        r->object[id] |= CBS_BLUR;
}

// What the local struct `number`, or any if -1, owns may be owned elsewhere now.
[[cccc::comptime]] void cb_do_spent(struct CbRun *r, int number) {
    int next = number < 0 ? 0 : r->f->local[number].places;
    while (number < 0 ? next < r->f->nplace : next >= 0) {
        int slot = number < 0 ? r->f->place[next] : next;
        cb_unplace(r, slot);
        CB_EACH_ID(id, r->slot[slot])
            if (r->object[id] & CBS_GONE)
                r->object[id] |= CBS_BLUR;
        next = number < 0 ? next + 1 : r->f->slot[slot].beside;
    }
}

// The value of `slot` is stored in the @owned place `to`, which owns it now.
[[cccc::comptime]] void cb_put_in(struct CbRun *r, int slot, int to) {
    unsigned long  value = r->slot[slot], placed = 0;
    struct CbSlot *s     = &r->f->slot[to];
    if (!s->overlaps && !s->taken && !s->loose_index && (s->own || !s->plain))
        CB_EACH_ID(id, value)
            if (r->object[id] & (CBS_OURS | CBS_PLACED) &&
                !(r->object[id] & CBS_MOVED))
                placed = cb_union(placed, CB_ONE(id), 0);
    unsigned long state[4];
    int           n = 0;
    CB_EACH_ID(id, placed)
        state[n++] = r->object[id];
    cb_give_up(r, value);
    n = 0;
    CB_EACH_ID(at, placed)
        r->object[at] =
            (state[n++] & ~(unsigned long)CBS_OURS) | CBS_PLACED;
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
                        r->owner[id], cb_as_owner(r->slot[r->f->slot[a].base]), 0);
            break;
        case CBO_KNOW: {
            if (r->f->slot[a].loose_index ||
                (r->f->nuse && cb_lost_index(r, a)))
                cb_lose(r, a, s->at);
            if (!(r->slot[a] & CBV_OTHER) || r->f->slot[a].lost)
                break;
            int base = r->f->slot[a].base;
            if (cb_unnoticed(r, a, s->c)) {
                r->slot[a]     = CB_ONE(s->c);
                r->object[s->c] = CBS_GONE;
                r->owner[s->c] = cb_union(
                    r->owner[s->c], base >= 0 ? cb_as_owner(r->slot[base]) : 0, 0);
                break;
            }
            cb_renew(r, s->c);
            r->object[s->c] =
                CBS_GONE | (r->f->slot[a].nullable ? CBS_NULL : 0);
            r->owner[s->c] = base >= 0 ? cb_as_owner(r->slot[base]) : 0;
            r->slot[a] = cb_union(r->slot[a] & ~(unsigned long)CBV_OTHER,
                                  CB_ONE(s->c), r->object);
            break;
        }
        case CBO_PART:
            cb_do_part(r, s);
            break;
        case CBO_TIE:
            if (!r->f->proves && r->f->origin[s->c] == CBT_INTO)
                break;
            cb_do_tie(r, s);
            break;
        case CBO_BEGIN:
            cb_do_begin(r, a);
            break;
        case CBO_OVER:
            cb_do_over(r, a, s->at);
            break;
        case CBO_HOME:
            r->object[r->f->slot[a].known] = CBS_GONE;
            break;
        case CBO_KEEP:
        case CBO_KEEPALL:
            cb_do_keep(r, s);
            break;
        case CBO_KEPT:
            if (r->report)
                cb_do_kept(r);
            break;
        case CBO_INDEX:
            cb_reindex(r, a, s->at);
            cb_move_index(r, s);
            break;
        // What a call may do is only told in @borrowed code.
        case CBO_CHANGE:
            if (r->f->proves)
                cb_change(r, s);
            cb_blur(r, r->slot[a]);
            r->changed = cb_union(r->changed, r->slot[a], 0) |
                         (cb_is_struct(NodeType(CallArgAt(s->at, s->b)))
                              ? CBV_OTHER
                              : 0);
            break;
        case CBO_OVERLAP:
            cb_overlap(r, s);
            break;
        case CBO_GLOBALS:
            if (r->f->proves)
                cb_globals(r, s->at);
            break;
        case CBO_EMPTY:
            cb_disown(r, a);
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
                if (cb_state(r, id) == CBS_GONE)
                    r->object[id] = CBS_LIVE;
                else if (cb_state(r, id) == (CBS_GONE | CBS_NULL))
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
                if (!(cb_state(r, id) & ~(unsigned long)(CBS_NONE | CBS_NULL)))
                    continue;
                r->object[id] |= exact || !cb_held(r, id, s->b) ? CBS_MOVED
                                                                : CBS_FREED;
                cb_doubt(r, id);
                r->freed[id]  = s->at;
                r->handed[id] = false;
                cb_spread(r, id, 0);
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
            if (NodeKind(s->at) != NK_FUNCALL &&
                NodeKind(s->at) != NK_BLOCK_CALL)
                cb_untold(r, a, r->slot[a], s->at,
                          "%s cannot be followed from here");
            else
                cb_check_pass(r, a, s->at);
            cb_give_up(r, r->slot[a]);
            break;
        case CBO_GIVEN:
            if (r->report) {
                cb_check_from(r, a, s->at);
                cb_check_local(r, a, s->at);
            }
            cb_give_up(r, r->slot[a]);
            break;
        case CBO_SPENT:
            cb_do_spent(r, a);
            break;
        case CBO_ARRAY:
            cb_blur(r, r->slot[a]);
            break;
        case CBO_RETURN:
        case CBO_STORE:
            if (r->report && s->op == CBO_RETURN) {
                cb_check_from(r, a, s->at);
                cb_check_local(r, a, s->at);
            }
            if (s->op == CBO_STORE && s->b == CBM_SHARE) {
                CB_EACH_ID(id, r->slot[a])
                    if (r->object[id] & CBS_GONE)
                        r->object[id] |= CBS_BLUR;
                break;
            }
            if (r->report && (s->op == CBO_RETURN || s->b))
                cb_use(r, a, CBU_PASS, s->at);
            if (!s->b)
                cb_untold(r, a, r->slot[a], s->at,
                          s->op == CBO_RETURN
                              ? "%s is owned, but the result of this function "
                                "is not declared @owned"
                              : "%s is owned, but is stored where nothing is "
                                "declared @owned");
            if (s->op == CBO_STORE && s->b == CBM_OWNED)
                cb_put_in(r, a, s->c - 1);
            else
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
        case CBO_APART:
            cb_part_elements(r, r->slot[a], r->slot[s->b]);
            break;
        case CBO_LOSE:
            cb_give_up(r, r->slot[a]);
            cb_set(r, a, CBV_OTHER, s->at, CBL_SILENT);
            break;
        case CBO_LOSEALL:
            cb_lose_all(r, s->b - 1, s->c, s->at);
            break;
        case CBO_WIPE:
            cb_wipe(r, s);
            break;
        case CBO_ZERO:
        case CBO_LENT:
            cb_clear(r, a, s->op == CBO_ZERO, s->at);
            break;
        case CBO_FORGET:
            cb_set(r, a, CBV_OTHER, s->at, CBL_SILENT);
            break;
    }
}

// ---- The fixpoint ----------------------------------------------------------

// Adds `from` to `into`, and returns whether that changed it. `back` is for an
// edge back to the start of a loop.
[[cccc::comptime]] bool cb_join(struct CbFn *f, unsigned long *into,
                                unsigned long *from, bool back) {
    int blocks = f->nslot + f->nobject, total = blocks + f->nobject,
        end    = total + 1 + f->nrow * (f->nrow - 1) / 2;
    if (!memcmp(into, from, end * sizeof *into))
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
    for (int i = total + 1; i < end; i++) {
        unsigned long both = into[i] & from[i], may = CB_ALL_GAPS & ~into[i],
                      more = into[i] & ~both;
        if (!more)
            continue;
        // What grows in a loop may grow to anything.
        if (back && may) {
            unsigned long below = (may & -may) - 1, upto = may;
            for (int by = 1; by < CB_GAPS; by *= 2)
                upto |= upto >> by;
            if (more & below)
                both &= ~below;
            if (more & ~upto)
                both &= upto;
        }
        into[i] = both;
        changed = true;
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
    if (!f->nslot || f->nobject >= CB_ID_MASK)
        return;
    cb_choose_rows(f);
    int  held = f->nslot + f->nobject, total = held + f->nobject,
         end   = total + 1 + f->nrow * (f->nrow - 1) / 2;
    long bytes = end * sizeof(unsigned long);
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
    if (loops && (long)count * (held + 1) > CB_MAX_STATE) {
        if (f->strict)
            cb_report(FnBody(f->fn), "%s is too large to check",
                      ObjName(f->fn));
        free(order);
        free(place);
        return;
    }
    unsigned long **in    = calloc(f->nblock, sizeof *in);
    bool           *dirty = calloc(f->nblock, 1);
    unsigned long  *now   = malloc(bytes);
    struct CbRun    r     = {f, now, now + f->nslot, now + held, now + total,
                             now + total + 1};
    r.made                = calloc(f->nobject + 1, sizeof *r.made);
    r.freed               = calloc(f->nobject + 1, sizeof *r.freed);
    r.ended               = calloc(f->nobject + 1, sizeof *r.ended);
    r.kept                = calloc(f->nslot + 1, sizeof *r.kept);
    r.seen                = calloc(f->nobject + 1, sizeof *r.seen);
    r.handed              = calloc(f->nobject + 1, 1);
    r.with                = calloc(f->nobject + 1, sizeof *r.with);
    r.next                = calloc(f->nobject + 1, sizeof *r.next);
    r.tied                = calloc(f->nslot + 1, sizeof *r.tied);
    r.vague               = calloc(f->nobject + 1, 1);
    r.told                = calloc(total + 1, 1);
    in[0]                 = calloc(end, sizeof(unsigned long));
    for (int i = 0; i < f->nslot; i++) {
        struct CbSlot *s = &f->slot[i];
        // What nothing was stored in yet is none.
        in[0][i] = s->whole ? CB_ONE(s->known) : s->home ? CBV_UNSET : CBV_OTHER;
        if (s->whole)
            in[0][f->nslot + s->known] = CBS_GONE;
    }
    // Until its declaration a local is none.
    for (int i = 0; i < f->nlocal; i++)
        if (f->local[i].slot >= 0)
            in[0][f->nslot + f->slot[f->local[i].slot].known] = CBS_NONE;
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
                int            to   = f->edge[e].to;
                unsigned long *word = 0, was = 0;
                if (f->nrow && f->edge[e].test) {
                    unsigned long out = cb_ruled_out(&r, &f->edge[e], &word);
                    was               = word ? *word : 0;
                    if (word)
                        *word |= out;
                }
                bool changed = !in[to];
                if (changed) {
                    in[to] = malloc(bytes);
                    memcpy(in[to], now, bytes);
                } else
                    changed = cb_join(f, in[to], now, place[to] <= k);
                if (word)
                    *word = was;
                if (!changed)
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
    free(place);
    free(r.made);
    free(r.freed);
    free(r.ended);
    free(r.kept);
    free(r.seen);
    free(r.handed);
    free(r.with);
    free(r.next);
    free(r.tied);
    free(r.vague);
    free(r.told);
}

#endif // __CCCC_BORROW_SOLVE_H
