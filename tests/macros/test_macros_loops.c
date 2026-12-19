// __builtin_ast_while / __builtin_ast_for / __builtin_ast_do_while. Loop nodes
// are statements, so they are checked through DumpAstGenToString().

#pragma cccc comptime include <cccc/reflection.h>
#include <string.h>

// Macro: builds a while node and returns its gen-dump string.
[[cccc::comptime]]
Node *while_gen_str(Node *cond, Node *body) {
    Node       *w = __builtin_ast_while(cond, body);
    const char *s = __builtin_dump_ast_gen_to_string(w);
    return __builtin_ast_string_literal(s);
}

// Macro: builds a for node and returns its gen-dump string.
[[cccc::comptime]]
Node *for_gen_str(Node *init, Node *cond, Node *inc, Node *body) {
    Node       *f = __builtin_ast_for(init, cond, inc, body);
    const char *s = __builtin_dump_ast_gen_to_string(f);
    return __builtin_ast_string_literal(s);
}

// Macro: builds a do-while node and returns its gen-dump string.
[[cccc::comptime]]
Node *do_while_gen_str(Node *body, Node *cond) {
    Node       *d = __builtin_ast_do_while(body, cond);
    const char *s = __builtin_dump_ast_gen_to_string(d);
    return __builtin_ast_string_literal(s);
}

int main(void) {
    int         dummy = 0;
    const char *ws    = while_gen_str(dummy, dummy);
    if (strcmp(ws, "MakeWhile(MakeVarRef(\"dummy\"), MakeVarRef(\"dummy\"))"))
        return 1;

    const char *fs = for_gen_str(dummy, dummy, dummy, dummy);
    if (strcmp(fs, "MakeFor(MakeVarRef(\"dummy\"), MakeVarRef(\"dummy\"), "
                   "MakeVarRef(\"dummy\"), MakeVarRef(\"dummy\"))"))
        return 2;

    const char *ds = do_while_gen_str(dummy, dummy);
    if (strcmp(ds,
               "MakeDoWhile(MakeVarRef(\"dummy\"), MakeVarRef(\"dummy\"))"))
        return 3;

    return 42;
}
