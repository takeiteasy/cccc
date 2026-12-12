// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: parameter 2 \('k'\) of comptime function 'scaled' is not 'Node \*'
// A member hook receives the receiver and each argument as a Node *.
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
