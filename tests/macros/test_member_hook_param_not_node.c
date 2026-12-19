// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: parameter 2 \('k'\) of comptime function 'scaled' is not 'Node \*'
// CCCC_EXPECT_STDERR: test_member_hook_param_not_node\.c:16:
// CCCC_EXPECT_STDERR: note: 'scaled' is defined at .*test_member_hook_param_not_node\.c:11
// A member hook receives the receiver and each argument as a Node *.
#pragma cccc comptime include <cccc/reflection.h>
struct V {
    int x;
};

[[cccc::comptime]] Node *scaled(Node *recv, int k) {
    return MakeIntLiteral(k);
}

[[cccc::comptime]] void reg(void) {
    RegisterMemberHook(GetType("struct V"), "scaled", __cccc_reflect(scaled));
}
reg();

int main(void) {
    struct V v = {1};
    return v.scaled(42);
}
