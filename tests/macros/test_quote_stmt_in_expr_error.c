// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: \$1 is a statement; use it as one
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *probe(void) {
    Node *s = MakeReturn(MakeIntLiteral(1));
    return Quote("{ int x = $1; }", s);
}

int main(void) {
    probe();
    return 0;
}
