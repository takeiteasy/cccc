// CCCC_FLAGS: --testing
// ObjInSystemHeader tells a program's functions from a system header's.

#include <cccc/reflection.h>
#include <cccc/testing.h>
#include <string.h>

#pragma cccc comptime begin
[[cccc::comptime]] void mark(Node *n) {
    int count = NodeChildCount(n);
    for (int i = 0; i < count; i++)
        mark(NodeChildAt(n, i));
    // is_system(f()) becomes the answer for f.
    if (NodeKind(n) == NK_FUNCALL && NodeKind(NodeLhs(n)) == NK_VAR &&
        !strcmp(ObjName(NodeVarObj(NodeLhs(n))), "is_system")) {
        Node *call = CallArgAt(n, 0);
        while (NodeKind(call) == NK_CAST)
            call = NodeLhs(call);
        ReplaceNode(n, MakeIntLiteral(
                           ObjInSystemHeader(NodeVarObj(NodeLhs(call)))));
    }
}
[[cccc::comptime]] Node *look(Obj *fn) {
    if (!strncmp(ObjName(fn), "test_", 5))
        mark(FnBody(fn));
    return 0;
}
[[cccc::comptime]] void install(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(look));
}
#pragma cccc comptime end
install();

int is_system(long value);
int here(void);

[[cccc::test]] void test_obj_in_system_header(void) {
    char text[4] = "abc";
    AssertEq(is_system(strlen(text)), 1);
    AssertEq(is_system(__builtin_memcmp(text, text, 1)), 1);
    AssertEq(is_system(here()), 0);
}
