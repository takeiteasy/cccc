// Test finite nested macro expansion under the default recursion limit.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *finish_step(Node *x) {
    return MakeBinary(NK_ADD, x, MakeIntLiteral(1));
}

[[cccc::comptime]]
Node *start_step(Node *x) {
    return Quote("finish_step($1)", x);
}

int main(void) {
    return start_step(41);
}
