// A comptime pass may rewrite the initializer of a pointer to variable-length
// rows in place. A native build still declares the pointer.

#include <cccc/reflection.h>

static int seen;

// `x = value` becomes `(seen++, x = value)` for every pointer initializer.
[[cccc::comptime]] void count_inits(Node *n) {
    if (!n)
        return;
    int kind = NodeKind(n);
    if (kind == NK_BLOCK) {
        for (int i = 0; i < NodeChildCount(n); i++)
            count_inits(NodeChildAt(n, i));
    } else if (kind == NK_EXPR_STMT) {
        count_inits(NodeLhs(n));
    } else if (kind == NK_ASSIGN && TypeKind(NodeType(NodeLhs(n))) == TK_PTR) {
        ReplaceNode(n, Quote("(seen++, $1)", CopyNode(n)));
    }
}

[[cccc::comptime]] void count_pass(Obj *fn) {
    count_inits(FnBody(fn));
}

[[cccc::comptime]] void install(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(count_pass));
}
install();

int main(void) {
    int n = 8;
    int m[2][n];
    m[1][7] = 40;
    int (*p)[n] = m, (*const q)[n] = p;
    return q[1][7] + seen;
}
