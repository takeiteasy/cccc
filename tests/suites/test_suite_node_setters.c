// CCCC_FLAGS: --testing
// A pass edits a body in place with the node setters and returns NULL; the
// body is retyped and refreshed as if the pass had returned it.

#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
int twice(int x) {
    return x * 2;
}

[[cccc::comptime]] bool starts_with(Obj *fn, const char *prefix) {
    return strncmp(ObjName(fn), prefix, strlen(prefix)) == 0;
}

// The first statement of a function body.
[[cccc::comptime]] Node *first(Obj *fn) {
    return BlockAt(FnBody(fn), 0);
}

[[cccc::comptime]] Node *return_value(Obj *fn) {
    return StripImplicit(NodeLhs(first(fn)));
}

[[cccc::comptime]] Node *rhs_pass(Obj *fn) {
    if (starts_with(fn, "rhs_"))
        NodeSetRhs(return_value(fn), MakeIntLiteral(41));
    return NULL;
}

[[cccc::comptime]] Node *lhs_pass(Obj *fn) {
    if (starts_with(fn, "lhs_"))
        NodeSetLhs(return_value(fn), MakeIntLiteral(40));
    return NULL;
}

[[cccc::comptime]] Node *replace_pass(Obj *fn) {
    if (starts_with(fn, "replace_"))
        ReplaceNode(return_value(fn), MakeIntLiteral(42));
    return NULL;
}

[[cccc::comptime]] Node *replace_wrap_pass(Obj *fn) {
    if (starts_with(fn, "wrap_")) {
        Node *v = return_value(fn);
        ReplaceNode(v, MakeBinary(NK_ADD, CopyNode(v), MakeIntLiteral(2)));
    }
    return NULL;
}

[[cccc::comptime]] Node *arg_pass(Obj *fn) {
    if (starts_with(fn, "arg_"))
        CallSetArg(return_value(fn), 0, MakeIntLiteral(21));
    return NULL;
}

[[cccc::comptime]] Node *branch_pass(Obj *fn) {
    if (!starts_with(fn, "branch_"))
        return NULL;
    Node *branch = first(fn);
    NodeSetCond(branch, MakeIntLiteral(0));
    NodeSetElse(branch, MakeReturn(MakeIntLiteral(42)));
    return NULL;
}

[[cccc::comptime]] Node *loop_pass(Obj *fn) {
    if (!starts_with(fn, "loop_"))
        return NULL;
    Node *loop = BlockAt(FnBody(fn), 1);
    NodeSetRhs(NodeCond(loop), MakeIntLiteral(3));
    return NULL;
}

[[cccc::comptime]] Node *unlink_pass(Obj *fn) {
    if (!starts_with(fn, "unlink_"))
        return NULL;
    Node *second = NodeNext(first(fn));
    NodeSetNext(first(fn), NodeNext(second));
    return NULL;
}

[[cccc::comptime]] Node *local_pass(Obj *fn) {
    if (!starts_with(fn, "local_"))
        return NULL;
    Node *tmp = MakeLocalVarUnique(GetType("int"));
    Node *ret = first(fn);
    NodeSetLhs(ret, MakeComma(MakeAssign(tmp, MakeIntLiteral(42)), tmp));
    return NULL;
}

// The template's goto is bound to the body's label once the body is refreshed.
[[cccc::comptime]] Node *jump_pass(Obj *fn) {
    if (starts_with(fn, "jump_"))
        ReplaceNode(BlockAt(FnBody(fn), 1), Quote("goto done;"));
    return NULL;
}

[[cccc::comptime]] void register_passes(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(rhs_pass));
    RegisterPass(PASS_FUNCTION, __cccc_reflect(lhs_pass));
    RegisterPass(PASS_FUNCTION, __cccc_reflect(replace_pass));
    RegisterPass(PASS_FUNCTION, __cccc_reflect(replace_wrap_pass));
    RegisterPass(PASS_FUNCTION, __cccc_reflect(arg_pass));
    RegisterPass(PASS_FUNCTION, __cccc_reflect(branch_pass));
    RegisterPass(PASS_FUNCTION, __cccc_reflect(loop_pass));
    RegisterPass(PASS_FUNCTION, __cccc_reflect(unlink_pass));
    RegisterPass(PASS_FUNCTION, __cccc_reflect(local_pass));
    RegisterPass(PASS_FUNCTION, __cccc_reflect(jump_pass));
}
register_passes();

int rhs_f(int a) {
    return a + 1;
}
int lhs_f(int a) {
    return a + 2;
}
int replace_f(void) {
    return 7;
}
int wrap_f(int a) {
    return a;
}
int arg_f(void) {
    return twice(1);
}
int branch_f(int a) {
    if (a)
        return 1;
    else
        return 2;
}
int loop_f(void) {
    int sum = 0;
    for (int i = 0; i < 1; i++)
        sum += 14;
    return sum;
}
int unlink_f(int *p) {
    *p = 42;
    *p = 0;
    return *p;
}
int local_f(void) {
    return 0;
}
int jump_f(void) {
    int r = 42;
    r     = 0;
done:
    return r;
}

[[cccc::test(return = 42)]]
int test_set_rhs(void) {
    return rhs_f(1);
}

[[cccc::test(return = 42)]]
int test_set_lhs(void) {
    return lhs_f(0);
}

[[cccc::test(return = 42)]]
int test_replace_node(void) {
    return replace_f();
}

[[cccc::test(return = 42)]]
int test_replace_node_with_a_wrapper_of_itself(void) {
    return wrap_f(40);
}

[[cccc::test(return = 42)]]
int test_call_set_arg(void) {
    return arg_f();
}

[[cccc::test(return = 42)]]
int test_set_cond_and_else(void) {
    return branch_f(1);
}

[[cccc::test(return = 42)]]
int test_set_loop_condition(void) {
    return loop_f();
}

[[cccc::test(return = 42)]]
int test_set_next_drops_a_statement(void) {
    int v = 7;
    unlink_f(&v);
    return v == 42 ? 42 : 1;
}

[[cccc::test(return = 42)]]
int test_setter_adds_a_local(void) {
    return local_f();
}

[[cccc::test(return = 42)]]
int test_replaced_statement_binds_its_label(void) {
    return jump_f();
}
