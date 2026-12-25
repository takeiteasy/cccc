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

// The flow graph: what a function does to its pointers, in the order it runs.
// Part of <cccc/borrow.h>.

#ifndef __CCCC_BORROW_FLOW_H
#define __CCCC_BORROW_FLOW_H

#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <cccc/reflection.h>
#include <stdlib.h>

#define CB_MAX_FIELDS 16 // pointers followed in one struct
#define CB_MAX_PATH   6  // members on a path that stores are compared with

// ---- Steps -----------------------------------------------------------------

// What one step does. `a` is the slot it is about.
#define CBO_NOP     0
#define CBO_SET     1  // a = the value `b` (CBV_*)
#define CBO_COPY    2  // a = slot b
#define CBO_ALLOC   3  // a = the new block c, null too if b
#define CBO_REALLOC 4  // a = the new block c, made from slot b
#define CBO_EXTERN  5  // a = the block c of someone else: b is CBE_*
#define CBO_RELEASE 6  // frees a, or hands it to the call: b is CBR_*
#define CBO_DEREF   7  // reads or writes through a
#define CBO_PASS    8  // gives a to a call: b is CBP_*
#define CBO_STORE   9  // puts a in memory: b is CBM_*, c the place + 1, or 0
#define CBO_RETURN  10 // returns a: from a function that returns an owner if b
#define CBO_EXIT    11 // leaves the function
#define CBO_END     12 // a goes out of scope
#define CBO_ISNULL  13 // only null gets here
#define CBO_NOTNULL 14 // only another value gets here
#define CBO_OWN     15 // a is declared @owned, whoever made it
#define CBO_LOSE    16 // a may have been changed, or handed on, unseen
#define CBO_LOSEALL 17 // the same for every place: by a store to b - 1, if any,
                       // or by a libc call if c
#define CBO_FORGET  18 // a held a value only within one expression
#define CBO_KNOW    19 // a, a place, is read: what is not known is block c
#define CBO_EMPTY   20 // a, a place, is about to be set
#define CBO_CHANGE  21 // argument b, in a, may lose what it owns to the call
#define CBO_OVERLAP 22 // arguments a and b may not reach one owner: c is CBC_*
#define CBO_GLOBALS 23 // the call may change what globals own
#define CBO_PART    24 // a = the address of the part a, inside what b holds
#define CBO_INDEX   25 // the index variable a changes: to variable b - 2 plus c,
                       // to c alone if b is 1, or to nothing known if it is 0
#define CBO_TIE     26 // block c, a result, may point into argument b, read
                       // from slot a
#define CBO_BEGIN   27 // the local a, in CbFn.local, is declared
#define CBO_OVER    28 // and its scope ends
#define CBO_HOME    29 // the address of the local whose slot is a is taken
#define CBO_KEEP    30 // a remembers b, stored in what c holds if that is a slot
#define CBO_KEPT    31 // the function ends: what was stored stays
#define CBO_KEEPALL 32 // CBO_KEEP, by the copy of a whole struct
#define CBO_WIPE    33 // the struct `at` is stored as a whole
#define CBO_ZERO    34 // the local a is filled with zeros
#define CBO_LENT    35 // a call may have written to the local a
#define CBO_GIVEN   36 // a is returned inside a struct
#define CBO_ARRAY   37 // a points into an array of structs
#define CBO_SPENT   38 // the local struct a, or any if -1, goes somewhere unseen
#define CBO_APART   39 // the pointers a and b are not equal

// Which of two arguments a call may change, and the number of each.
#define CBC_FIRST        1
#define CBC_SECOND       2
#define CBC_ARGS(i, j)   ((i) << 2 | (j) << 16)
#define CBC_FIRST_ARG(c) ((c) >> 2 & 0x3fff)
#define CBC_SECOND_ARG(c) ((c) >> 16)

// What CbFn.origin says of a block that no place holds. A result of a call has
// one of the next three.
#define CBT_NONE   -1
#define CBT_INTO   -2 // it may point into the arguments, or what they own
#define CBT_SAID   -3 // the same, and its declaration says so
#define CBT_INSIDE -4 // into their own memory
#define CBT_STACK  -5 // `alloca` made it

// What becomes of an address that is being taken.
#define CBH_OUT  0 // it may be kept
#define CBH_LENT 1 // it is given to a call that does not keep it
#define CBH_USED 2 // it is read or written through right there

// The values that are no block, as bits of a slot.
#define CBV_NULL  1
#define CBV_UNSET 2
#define CBV_OTHER 4

// How a call takes a pointer.
#define CBP_BORROW 0 // it only uses it
#define CBP_UNKNOWN 1 // nothing says

// What a pointer is stored in.
#define CBM_PLAIN 0 // nothing is @owned there
#define CBM_OWNED 1 // an @owned place
#define CBM_BLUR  2 // one, but nothing says more about it
#define CBM_SHARE 3 // the copy of a struct

// What a call does with a pointer it takes.
#define CBR_FREE 0 // frees what it points to
#define CBR_HAND 1 // and what that owns
#define CBR_BLUR 2 // nothing says: it takes a `void *`

// What a new block is. Also how sure an allocator is to make one.
#define CBA_MADE  0 // made
#define CBA_MAYBE 1 // null if it failed, which a test of the pointer tells
#define CBA_TOLD  2 // the function's result tells

// Someone else's block.
#define CBE_GIVEN  0
#define CBE_MAYBE  1 // or null
#define CBE_UNTOLD 2 // nothing says whose it is

struct CbStep {
    int   op, a, b, c;
    Node *at;
};

struct CbBlock {
    int first, count; // its steps
    int edge;         // its first edge, or -1
};

struct CbEdge {
    int to, next;
    int test; // the place in CbFn.test + 1 of what holds here, or its negative
              // for what does not
};

// `x - y op by`, of index variables. Either is -1 for nothing.
struct CbTest {
    int  op, x, y;
    long by;
    bool weak; // the order may be another one than that of the numbers
};

// A scope of the source, for the variables a jump leaves behind.
struct CbScope {
    int parent;
    int first, count; // in CbFn.scoped
};

// Which element: `var * scale + by` bytes from the first.
struct CbIndex {
    int  var; // in CbFn.index, or -1
    long scale, by, size;
    bool some;  // nothing says which
    bool given; // written, unlike in `*p`
};

struct CbIndexVar {
    Obj *var;
    bool used; // an element is chosen by it
    bool lost; // its address is taken
    int  row;  // in CbRun.apart + 1, or 0
};

struct CbSlot {
    Obj  *var;  // or NULL for a temporary or a place
    Node *path; // a place: `s->next`
    Obj  *start; // the variable the path starts from
    Member *last; // the member it ends in, or NULL for an element
    int   root; // the slot of the variable the path starts from, or -1
    int   next; // the next place with the same root, or -1
    int   places; // the first place that starts from this one, or -1
    int   base;   // a place: the slot of the pointer or struct it is read from
    int   known;  // the block that stands for what it holds, or -1
    bool  owned, nullable; // as it is declared
    bool  global; // or in a global
    bool  fixed;  // points to const, or is a const struct
    bool  whole;  // not a pointer but a struct: it always holds `known`
    bool  place; // memory others may write to
    bool  part;  // not a pointer but a struct inside `base`
    bool  element; // of an array: `index` says which
    bool  indexed; // an index is written on its path
    bool  loose_index; // an index on its path is not followed
    struct CbIndex index;
    bool  lost;  // its address is taken: cannot be followed
    bool  declared;
    bool  shadow; // what was last stored in a place, then what that was in
    bool  home;   // the second of those
    int   kept;   // a place: its shadow, or 0
    int   copy;   // a temporary: the slot it was read from + 1, or 0
    int   beside; // the next place whose path starts from the same local, or -1
    bool  plain;  // a place: only members lead there, and no union
    bool  own;    // and only this function can reach it
    // The members that lead to a place, itself first. None if there are too
    // many, or if anything else in memory does.
    Member *via[CB_MAX_PATH];
    int     nvia;
    bool    overlaps; // a union leads there
    bool    taken; // the address of such a member is taken
};

struct CbLocal {
    Obj *var;
    int  slot; // that stands for its memory, or -1
    int  places; // the first place whose path starts from it, or -1
    bool out;    // something may have kept its address
};

struct CbJump {
    int         block, scope;
    Node       *at;
    const char *label;
};

// An open-addressed table from a pointer to a non-zero int.
struct CbMap {
    const void **key;
    int         *value;
    int          mask, count;
};

struct CbFn {
    Obj            *fn;
    struct CbStep  *step;
    int             nstep, step_cap;
    struct CbBlock *block;
    int             nblock, block_cap;
    struct CbEdge  *edge;
    int             nedge, edge_cap;
    struct CbScope *scope;
    int             nscope, scope_cap;
    int            *scoped; // slots, by the scope they are declared in
    int             nscoped, scoped_cap;
    struct CbSlot  *slot;
    int             nslot, slot_cap;
    struct CbJump  *jump, *label;
    int             njump, jump_cap, nlabel, label_cap;
    int            *temp; // free temporaries' slots, reused by depth
    int             ntemp, temp_cap, depth;
    struct CbMap    vars;
    struct CbMap    locals; // variables, by their place in `local` + 1
    struct CbLocal *local;
    int             nlocal, local_cap;
    int             nshadow;
    struct CbMap    taken; // the pointer members whose address is taken
    bool            keep; // the address being taken goes somewhere
    int             holder; // CBH_*, for that address
    int            *lent; // locals lent to the call being built
    int             nlent, lent_cap;
    struct CbMap    named; // the pointer members the function names or returns
    bool            noted;
    struct CbMap    shares; // by struct: what cb_shares answered
    bool            copying; // a place is made for a copy
    int             ncopied; // places made like that
    int             ncopied_part;
    // What holds the pointers in the struct the last call returned.
    int             made[CB_MAX_FIELDS], nmade;
    int             at;      // the block being filled
    int             inside;  // the innermost scope
    int             brk, brk_scope, cont, cont_scope;
    Node           *choice;  // the switch being walked
    int             head;    // and the block that chooses
    bool            defaulted;
    int            *origin; // the place a block was read from, or CBT_*
    int             nobject, origin_cap;
    int             nresult; // blocks tied to arguments
    int            *given;   // by parameter: its block, or -1
    struct CbMap    wholes;
    struct CbMap    indexes; // variables, by their place in `index` + 1
    struct CbIndexVar *index;
    int             nindex, index_cap;
    struct CbTest  *test;
    int             ntest, test_cap;
    int             nrow; // index variables that are compared, and constants
    struct CbStep  *use; // slot `b` has index variable `a` on its path
    int             nuse, use_cap;
    int            *part; // every part's slot
    int             npart, part_cap;
    Obj            *moving; // the pointer being assigned
    int             through; // what the last lvalue was read through, or -1
    int            *loose; // hidden variables this expression has set
    int             nloose, loose_cap;
    int            *place; // every place's slot
    int             nplace, place_cap;
    Obj           **alias; // `T *tmp = &a`, for `a op= b`
    Node          **target; // what each stands for
    int             nalias, alias_cap;
    bool            main, strict, owner;
    bool            proves; // some of it is @borrowed
    bool            promises; // a parameter is @noescape
    Node           *opaque; // what cannot be followed
};

#define CB_GROW(f, array, count, cap)                                          \
    do {                                                                       \
        if ((f)->count == (f)->cap) {                                          \
            (f)->cap   = (f)->cap * 2 + 16;                                    \
            (f)->array = realloc((f)->array, (f)->cap * sizeof *(f)->array);   \
        }                                                                      \
    } while (0)

// Declares `count` and `kid`, the children of `n`, on the caller's stack.
#define CB_CHILDREN(n, count, kid)                                             \
    int    count = NodeChildCount(n);                                          \
    Node **kid   = __builtin_alloca((count + 1) * sizeof *kid);                \
    if (count)                                                                 \
    NodeChildren(n, kid, count)

// ---- Building it -----------------------------------------------------------

[[cccc::comptime]] int cb_hash(struct CbMap *map, const void *key) {
    unsigned long bits = (unsigned long)key;
    return (int)((bits ^ (bits >> 4) ^ (bits >> 13)) & map->mask);
}

[[cccc::comptime]] int cb_map_get(struct CbMap *map, const void *key) {
    if (!map->count)
        return 0;
    for (int at = cb_hash(map, key); map->key[at]; at = (at + 1) & map->mask)
        if (map->key[at] == key)
            return map->value[at];
    return 0;
}

[[cccc::comptime]] void cb_map_add(struct CbMap *map, const void *key,
                                   int value) {
    if (2 * (map->count + 1) > map->mask) {
        struct CbMap old = *map;
        map->mask  = old.key ? 2 * old.mask + 1 : 31;
        map->key   = calloc(map->mask + 1, sizeof *map->key);
        map->value = calloc(map->mask + 1, sizeof *map->value);
        map->count = 0;
        for (int i = 0; old.key && i <= old.mask; i++)
            if (old.key[i])
                cb_map_add(map, old.key[i], old.value[i]);
        free(old.key);
        free(old.value);
    }
    int at = cb_hash(map, key);
    while (map->key[at])
        at = (at + 1) & map->mask;
    map->key[at]   = key;
    map->value[at] = value;
    map->count++;
}

[[cccc::comptime]] int cb_block(struct CbFn *f) {
    CB_GROW(f, block, nblock, block_cap);
    f->block[f->nblock] = (struct CbBlock){-1, 0, -1};
    return f->nblock++;
}

[[cccc::comptime]] void cb_edge(struct CbFn *f, int from, int to) {
    CB_GROW(f, edge, nedge, edge_cap);
    f->edge[f->nedge]   = (struct CbEdge){to, f->block[from].edge, 0};
    f->block[from].edge = f->nedge++;
}

// Fills `block` from here on. Its steps are contiguous, so a block is filled
// in one go.
[[cccc::comptime]] void cb_enter(struct CbFn *f, int block) {
    f->at                 = block;
    f->block[block].first = f->nstep;
}

[[cccc::comptime]] struct CbStep *cb_step(struct CbFn *f, int op, int a, int b,
                                          Node *at) {
    CB_GROW(f, step, nstep, step_cap);
    struct CbStep *s = &f->step[f->nstep++];
    s->op            = op;
    s->a             = a;
    s->b             = b;
    s->c             = 0;
    s->at            = at;
    f->block[f->at].count++;
    return s;
}

// Continues in a block of its own, which nothing falls into.
[[cccc::comptime]] void cb_cut(struct CbFn *f) {
    cb_enter(f, cb_block(f));
}

[[cccc::comptime]] int cb_slot(struct CbFn *f, Obj *var) {
    CB_GROW(f, slot, nslot, slot_cap);
    f->slot[f->nslot] = (struct CbSlot){.var = var, .root = -1, .next = -1, .places = -1,
                                         .base = -1, .known = -1, .beside = -1};
    return f->nslot++;
}

// A temporary, until `f->depth` goes back below it.
[[cccc::comptime]] int cb_temp(struct CbFn *f) {
    if (f->depth == f->ntemp) {
        CB_GROW(f, temp, ntemp, temp_cap);
        int slot            = cb_slot(f, 0);
        f->temp[f->ntemp++] = slot;
    }
    f->slot[f->temp[f->depth]].copy = 0;
    return f->temp[f->depth++];
}

// Ends what the expression made since there were `depth` temporaries and
// `loose` hidden variables.
[[cccc::comptime]] void cb_settle(struct CbFn *f, int depth, int loose,
                                  Node *at) {
    for (int i = loose; i < f->nloose; i++)
        cb_step(f, CBO_FORGET, f->loose[i], 0, at);
    for (int i = depth; i < f->depth; i++)
        cb_step(f, CBO_END, f->temp[i], 0, at);
}

[[cccc::comptime]] int cb_open_scope(struct CbFn *f) {
    int outer = f->inside;
    CB_GROW(f, scope, nscope, scope_cap);
    f->scope[f->nscope] = (struct CbScope){outer, -1, 0};
    f->inside           = f->nscope++;
    return outer;
}

// The scope's variables are a list threaded through `scoped`: pairs of a slot,
// or -1 less a place in `local`, and the index of the one declared before it.
[[cccc::comptime]] void cb_declare(struct CbFn *f, int slot) {
    if (f->nscoped + 2 > f->scoped_cap) {
        f->scoped_cap = f->scoped_cap * 2 + 16;
        f->scoped     = realloc(f->scoped, f->scoped_cap * sizeof *f->scoped);
    }
    f->scoped[f->nscoped]     = slot;
    f->scoped[f->nscoped + 1] = f->scope[f->inside].first;
    f->scope[f->inside].first = f->nscoped;
    f->nscoped += 2;
}

// The variables of the scopes from `from` out to `to`, not included, end.
[[cccc::comptime]] void cb_leave(struct CbFn *f, int from, int to, Node *at) {
    for (int s = from; s != to && s >= 0; s = f->scope[s].parent)
        for (int i = f->scope[s].first; i >= 0; i = f->scoped[i + 1]) {
            int  slot = f->scoped[i];
            if (slot < 0) {
                if (ObjCleanup(f->local[-slot - 1].var))
                    cb_step(f, CBO_LENT, -slot - 1, 0, at);
                cb_step(f, CBO_OVER, -slot - 1, 0, at);
                continue;
            }
            Obj *var  = f->slot[slot].var;
            if (var && ObjCleanup(var))
                cb_step(f, CBO_LOSE, slot, 0, at);
            cb_step(f, CBO_END, slot, 0, at);
        }
}

// The innermost scope around both.
[[cccc::comptime]] int cb_common_scope(struct CbFn *f, int a, int b) {
    for (int x = a; x >= 0; x = f->scope[x].parent)
        for (int y = b; y >= 0; y = f->scope[y].parent)
            if (x == y)
                return x;
    return -1;
}

[[cccc::comptime]] void cb_free(struct CbFn *f) {
    free(f->step);
    free(f->block);
    free(f->edge);
    free(f->scope);
    free(f->scoped);
    free(f->slot);
    free(f->jump);
    free(f->label);
    free(f->temp);
    free(f->loose);
    free(f->place);
    free(f->alias);
    free(f->target);
    free(f->origin);
    free(f->given);
    free(f->indexes.key);
    free(f->indexes.value);
    free(f->index);
    free(f->test);
    free(f->use);
    free(f->part);
    free(f->wholes.key);
    free(f->wholes.value);
    free(f->local);
    free(f->lent);
    free(f->taken.key);
    free(f->taken.value);
    free(f->named.key);
    free(f->named.value);
    free(f->shares.key);
    free(f->shares.value);
    free(f->locals.key);
    free(f->locals.value);
    free(f->vars.key);
    free(f->vars.value);
}

#endif // __CCCC_BORROW_FLOW_H
