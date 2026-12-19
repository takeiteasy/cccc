// __builtin_dump_tree / __builtin_dump_ast_gen (print and to_string forms).
// DumpAstGen output is compilable: each `rebuilt_*` function below is a dump
// pasted back in, and dumps to the same text.

#pragma cccc comptime include <cccc/reflection.h>
#include <string.h>

struct S {
    int x;
};

int add(int a, int b) { return a + b; }

[[cccc::comptime]]
Node *dump_and_pass(Node *n) {
    __builtin_dump_tree(n);
    __builtin_dump_ast_gen(n);
    return n;
}

[[cccc::comptime]]
Node *tree_string(Node *n) {
    return __builtin_ast_string_literal(__builtin_dump_tree_to_string(n));
}

[[cccc::comptime]]
Node *gen_string(Node *n) {
    return __builtin_ast_string_literal(__builtin_dump_ast_gen_to_string(n));
}

[[cccc::comptime]]
Node *rebuilt_binary(void) {
    Node *n = MakeBinary(NK_ADD, MakeIntLiteral(1), MakeIntLiteral(2));
    return MakeStringLiteral(DumpAstGenToString(n));
}

[[cccc::comptime]]
Node *rebuilt_call(void) {
    Node *n = MakeFuncCall(MakeVarRef("add"),
                           ((Node *[]){MakeVarRef("v"), MakeIntLiteral(3)}), 2);
    return MakeStringLiteral(DumpAstGenToString(n));
}

[[cccc::comptime]]
Node *rebuilt_pointer_cast(void) {
    Node *n = MakeCast(MakeVarRef("p"), MakePointer(MakeConst(GetType("char"))));
    return MakeStringLiteral(DumpAstGenToString(n));
}

[[cccc::comptime]]
Node *rebuilt_block(void) {
    Node *n = MakeBlock(
        ((Node *[]){MakeExprStmt(MakeVarRef("v")),
                    MakeReturn(MakeMember(MakeVarRef("s"), "x"))}),
        2);
    return MakeStringLiteral(DumpAstGenToString(n));
}

[[cccc::comptime]]
Node *block_string(Node *v, Node *member) {
    Node *n = MakeBlock(((Node *[]){MakeExprStmt(v), MakeReturn(member)}), 2);
    return MakeStringLiteral(DumpAstGenToString(n));
}

int main(void) {
    int x = dump_and_pass(7);
    if (x != 7)
        return 1;

    const char *tree = tree_string(42);
    if (!strstr(tree, "NUM"))
        return 2;

    if (strcmp(gen_string(42), "MakeIntLiteral(42)"))
        return 3;

    const char *binary =
        "MakeBinary(NK_ADD, MakeIntLiteral(1), MakeIntLiteral(2))";
    if (strcmp(gen_string(1 + 2), binary) || strcmp(rebuilt_binary(), binary))
        return 4;

    int         v    = 2;
    const char *call = "MakeFuncCall(MakeVarRef(\"add\"), "
                       "((Node*[]){MakeVarRef(\"v\"), MakeIntLiteral(3)}), 2)";
    if (strcmp(gen_string(add(v, 3)), call) || strcmp(rebuilt_call(), call))
        return 5;

    const char *p    = "";
    const char *cast = "MakeCast(MakeVarRef(\"p\"), "
                       "MakePointer(MakeConst(GetType(\"char\"))))";
    if (strcmp(gen_string((const char *)p), cast) ||
        strcmp(rebuilt_pointer_cast(), cast))
        return 6;

    struct S    s     = {1};
    const char *block = "MakeBlock(((Node*[]){MakeExprStmt(MakeVarRef(\"v\")), "
                        "MakeReturn(MakeMember(MakeVarRef(\"s\"), \"x\"))}), 2)";
    if (strcmp(block_string(v, s.x), block) || strcmp(rebuilt_block(), block))
        return 7;

    if (strcmp(gen_string("q\"z"), "MakeStringLiteral(\"q\\\"z\")"))
        return 8;

    return 42;
}
