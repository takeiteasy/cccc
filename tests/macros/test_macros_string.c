// Test pragma macro with string literal generation

#pragma cccc comptime include <cccc/reflection.h>
#include <string.h>

// Define a pragma macro that generates a string literal
[[cccc::comptime]]
Node *make_hello(void) {
    return __builtin_ast_string_literal("Hello, World!");
}

int main(void) {
    const char *msg = make_hello();

    if (strcmp(msg, "Hello, World!") != 0) {
        return 1;
    }

    return 42;
}
