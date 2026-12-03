// EXPECT_COMPILE_ERROR: GetType: unknown type name 'union Pair'
struct Pair {
    int a, b;
};

[[cccc::comptime]]
Node *size_of_union(void) {
    return MakeIntLiteral((int)TypeSize(GetType("union Pair")));
}

int main(void) {
    return size_of_union();
}
