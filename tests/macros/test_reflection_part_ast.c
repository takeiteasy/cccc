// One part of the comptime API works on its own: ast.h pulls in its handles.

#pragma cccc comptime include <cccc/comptime/ast.h>
[[cccc::comptime]]
Node *five(void) {
    return MakeIntLiteral(5);
}

int main(void) {
    return five() + 37;
}
