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

#include "ast_walk.h"
#include <stdint.h>
#include <stdlib.h>

// The walk uses an explicit heap stack, not recursion: a large program chains
// thousands of statements through `next` and nests expressions deep enough to
// overflow the C stack. The pointer-identity set is load-bearing: a node
// reachable through several fields (a switch's case_next overlaps its body's
// next-chain) would otherwise have its whole subtree pushed once per path,
// which is exponential on a shared graph. A node is marked when popped.
bool node_set_add(NodeSet *set, Node *n) {
    if (set->count * 4 >= set->cap * 3) { // grow at 75% load (also the
                                          // initial 0/0 case)
        int    old_cap = set->cap;
        Node **old     = set->slots;
        set->cap       = old_cap ? old_cap * 2 : 1024;
        set->slots     = calloc(set->cap, sizeof(*set->slots));
        set->count     = 0;
        for (int i = 0; i < old_cap; i++)
            if (old[i])
                node_set_add(set, old[i]); // reinsert into the new table
        free(old);
    }
    uintptr_t h = (uintptr_t)n >> 4;       // Node* is always more than 16-byte
                                           // aligned in practice; spreads bits
    int idx = (int)(h & (uintptr_t)(set->cap - 1));
    while (set->slots[idx] && set->slots[idx] != n)
        idx = (idx + 1) & (set->cap - 1);
    if (set->slots[idx] == n)
        return false; // already present
    set->slots[idx] = n;
    set->count++;
    return true;
}

// Writes the children numbered [first, first + capacity) to `out` and returns
// how many there are.
static int walk_children(Node *n, int first, Node **out, int capacity) {
    // The fields serialize_ast_walk descends into, without the aliases (a
    // switch's case chain) that lead to nodes reached otherwise. Only `body`
    // and `args` are lists.
    Node *fields[] = {n->lhs,
                      n->rhs,
                      node_ctl(n)->cond,
                      node_ctl(n)->then,
                      node_ctl(n)->els,
                      node_ctl(n)->init,
                      node_ctl(n)->inc,
                      node_atom(n)->cas_addr,
                      node_atom(n)->cas_old,
                      node_atom(n)->cas_new,
                      node_atom(n)->atomic_expr,
                      n->body,
                      n->args};
    size_t nfields = sizeof(fields) / sizeof(*fields);
    int    seen    = 0;
    for (size_t i = 0; i < nfields; i++)
        for (Node *c = fields[i]; c; c = i + 2 >= nfields ? c->next : NULL) {
            if (seen >= first && seen - first < capacity)
                out[seen - first] = c;
            seen++;
        }
    return seen;
}

int node_child_list(Node *n, Node **out, int capacity) {
    return walk_children(n, 0, out, capacity);
}

Node *node_child_at(Node *n, int index) {
    Node *found = NULL;
    walk_children(n, index, &found, 1);
    return found;
}

// A node kind with a child field not listed here is not descended into.
void serialize_ast_walk(Node *root, void (*visit)(Node *, void *), void *ctx) {
    Node  **stack = NULL;
    int     len = 0, cap = 0;
    NodeSet seen = {0};
#define AST_WALK_1044_PUSH(child)                                              \
    do {                                                                       \
        Node *__c = (child);                                                   \
        if (__c) {                                                             \
            if (len == cap) {                                                  \
                cap   = cap ? cap * 2 : 256;                                   \
                stack = realloc(stack, cap * sizeof(*stack));                  \
            }                                                                  \
            stack[len++] = __c;                                                \
        }                                                                      \
    } while (0)

    AST_WALK_1044_PUSH(root);
    while (len > 0) {
        Node *n = stack[--len];
        if (!node_set_add(&seen, n))
            continue; // already visited via another path
        visit(n, ctx);
        AST_WALK_1044_PUSH(n->lhs);
        AST_WALK_1044_PUSH(n->rhs);
        AST_WALK_1044_PUSH(node_ctl(n)->cond);
        AST_WALK_1044_PUSH(node_ctl(n)->then);
        AST_WALK_1044_PUSH(node_ctl(n)->els);
        AST_WALK_1044_PUSH(node_ctl(n)->init);
        AST_WALK_1044_PUSH(node_ctl(n)->inc);
        AST_WALK_1044_PUSH(n->body);
        AST_WALK_1044_PUSH(n->args);
        AST_WALK_1044_PUSH(node_ctl(n)->case_next);
        AST_WALK_1044_PUSH(node_ctl(n)->default_case);
        AST_WALK_1044_PUSH(node_atom(n)->cas_addr);
        AST_WALK_1044_PUSH(node_atom(n)->cas_old);
        AST_WALK_1044_PUSH(node_atom(n)->cas_new);
        AST_WALK_1044_PUSH(node_atom(n)->atomic_expr);
        AST_WALK_1044_PUSH(n->next);
    }
#undef AST_WALK_1044_PUSH
    free(stack);
    free(seen.slots);
}
