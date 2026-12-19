// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_handle_type_to_node\.c:14:.*
// CCCC_EXPECT_STDERR: a Type \* is not a Node \*
// One handle passed where another is expected.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *same(Node *n) {
    return n;
}

[[cccc::comptime]]
Node *f(void) {
    return same(GetType("int"));
}

int main(void) {
    return f();
}
