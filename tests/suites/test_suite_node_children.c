// CCCC_FLAGS: --testing
// NodeChildren writes the nodes NodeChildAt returns.

#include <cccc/reflection.h>
#include <cccc/testing.h>
#include <stdatomic.h>

#pragma cccc comptime begin
[[cccc::comptime]] void compare(Node *n, int *nodes, int *bad) {
    int    count = NodeChildCount(n);
    Node **kid   = __builtin_alloca(count * sizeof *kid);
    ++*nodes;
    if (NodeChildren(n, kid, count) != count || NodeChildren(n, 0, 0) != count)
        ++*bad;
    // A shorter array gets the first children and nothing past its end.
    if (count > 1) {
        Node *first[2] = {0, 0};
        if (NodeChildren(n, first, 1) != count || first[0] != kid[0] ||
            first[1])
            ++*bad;
    }
    for (int i = 0; i < count; i++) {
        // What was written is usable before anything else has returned it.
        (void)NodeKind(kid[i]);
        if (kid[i] != NodeChildAt(n, i))
            ++*bad;
        compare(kid[i], nodes, bad);
    }
}

[[cccc::comptime]] void answer(Node *n, int result) {
    int count = NodeChildCount(n);
    for (int i = 0; i < count; i++)
        answer(NodeChildAt(n, i), result);
    if (NodeKind(n) == NK_FUNCALL && NodeKind(NodeLhs(n)) == NK_VAR &&
        !strcmp(ObjName(NodeVarObj(NodeLhs(n))), "walked"))
        ReplaceNode(n, MakeIntLiteral(result));
}

[[cccc::comptime]] Node *walk_pass(Obj *fn) {
    int nodes = 0, bad = 0;
    if (strncmp(ObjName(fn), "test_", 5))
        return 0;
    compare(FnBody(fn), &nodes, &bad);
    answer(FnBody(fn), bad ? -bad : nodes);
    return 0;
}

[[cccc::comptime]] void install(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(walk_pass));
}
#pragma cccc comptime end
install();

int walked(void);

static int three(int a, int b, int c) { return a + b + c; }

[[cccc::test]] void test_every_kind_of_child(void) {
    _Atomic int shared = 1;
    int         total = 0, expected = 1;
    for (int i = 0; i < 3; i++) {
        if (i)
            total += three(i, i + 1, i + 2);
        else
            total--;
    }
    switch (total) {
    case 1:
        total = 2;
        break;
    default:
        total = total ? ({ int t = total; t + 1; }) : 0;
    }
    atomic_compare_exchange_strong(&shared, &expected, 3);
    atomic_fetch_add(&shared, 1);
    int pair[2] = {total, expected};
    AssertEq(pair[0], 15);
    AssertTrue(walked() > 100);
}

[[cccc::test]] void test_a_leaf(void) {
    AssertTrue(walked() > 0);
}
