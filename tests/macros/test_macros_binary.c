// Test pragma macro with binary expression generation

// Define a pragma macro that generates: (a + b) * 2
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *double_sum(Node *a, Node *b) {
    Node *sum = __builtin_ast_binary(NK_ADD, a, b);
    Node *two = __builtin_ast_int_literal(2);
    return __builtin_ast_binary(NK_MUL, sum, two);
}

int main(void) {
    // This should expand to: (3 + 4) * 2 = 14
    int result = double_sum(3, 4);

    if (result != 14) {
        return 1;
    }

    // Test with different values: (10 + 5) * 2 = 30
    int result2 = double_sum(10, 5);
    if (result2 != 30) {
        return 2;
    }

    return 42;
}
