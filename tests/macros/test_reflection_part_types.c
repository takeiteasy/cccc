// types.h alone reads the type system; its macros reach the AST builders.

#pragma cccc comptime include <cccc/comptime/types.h>
[[cccc::comptime]]
Node *long_size(void) {
    return MakeIntLiteral(TypeSize(GetType("long")));
}

int main(void) {
    return long_size() + 34;
}
