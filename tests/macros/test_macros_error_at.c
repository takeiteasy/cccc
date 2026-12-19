// EXPECT_COMPILE_ERROR
// __builtin_macro_error_at emits a source-located error and
// fails compilation.

// Macro that always errors with a located message.
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *always_error(Node *n) {
    __builtin_macro_error_at(n, "always_error: this argument is not allowed");
    return n; // unreachable
}

int main(void) {
    int x = always_error(42); // compiler error should point here
    return x;
}
