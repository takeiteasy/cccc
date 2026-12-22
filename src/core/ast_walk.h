#pragma once

#include "ast.h"

// Pointer-identity set of nodes, open-addressed.
typedef struct {
    Node **slots;
    int    cap; // power of two, 0 means not yet allocated
    int    count;
} NodeSet;

// Adds `n`; false when it was already present. Grows at 75% load.
bool node_set_add(NodeSet *set, Node *n);

// The `index`th direct child of `n` (lists counted element by element), or
// NULL past the last one; `count`, when given, gets the number of children.
Node *node_child_at(Node *n, int index, int *count);

// Iterative (explicit stack), pointer-identity-deduped AST walk: safe over the
// heavily-shared Node graph, unlike naive recursion. Visits every statement and
// expression child field once.
void serialize_ast_walk(Node *root, void (*visit)(Node *, void *), void *ctx);
