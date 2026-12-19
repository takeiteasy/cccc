// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_tokq_node_splice\.c:11:.*
// CCCC_EXPECT_STDERR: a Node \* is not a Token \*
// Splices are Token lists only.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *f(void) {
    Token *t = ```
        a
        ${MakeIntLiteral(1)}
    ```;
    return MakeIntLiteral(42);
}

int main(void) {
    return f();
}
