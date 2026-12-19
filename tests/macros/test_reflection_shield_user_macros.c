// A source file's macros do not expand inside the comptime headers.

#define __builtin_ast_int_literal broken
#define TK_VOID 99
#define MakeBinary(a, b) broken

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *five(void) {
    return MakeIntLiteral(5);
}

int main(void) {
    return five() + 37;
}
