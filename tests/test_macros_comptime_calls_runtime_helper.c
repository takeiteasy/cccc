// Comptime code calls an ordinary function defined earlier in the file.

#pragma cccc comptime include <cccc/reflection.h>
int runtime_helper(int n) {
    return n + 1;
}

[[cccc::comptime]]
Node *uses_runtime_helper(void) {
    return MakeIntLiteral(runtime_helper(41));
}

int main(void) {
    return uses_runtime_helper();
}
