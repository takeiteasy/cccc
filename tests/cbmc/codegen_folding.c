// fold_int() gives what C gives, for every operator and integer type.
#include "codegen_emit.c"
#include "folding.h"

void *walk_memo_get(WalkMemo *m, const Node *n) {
    return NULL;
}
void walk_memo_put(WalkMemo *m, const Node *n, void *val, long work_since) {}

_Thread_local WalkMemo cg_fold_memo;

static void check(Case *c) {
    long long out;
    if (fold_int(&c->node, &out))
        __CPROVER_assert(out == c->expected, "fold_int gives the C result");
    else
        __CPROVER_assert(c->may_refuse, "fold_int folds what is defined");
}
