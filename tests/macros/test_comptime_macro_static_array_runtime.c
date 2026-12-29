// EXPECT_COMPILE_ERROR: a static array must have a constant length
#pragma cccc comptime include <cccc/reflection.h>

[[cccc::comptime]]
Node *NEXT(Node *n) {
    return MakeBinary(NK_ADD, n, MakeIntLiteral(1));
}

int main(int argc, char **argv) {
    static int table[NEXT(argc)];
    return sizeof(table);
}
