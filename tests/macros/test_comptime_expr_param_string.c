// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: parameter 1 \('src'\) of comptime function 'f' is not 'Node \*'
// A comptime call in an initializer passes its arguments as Node *, so a
// string parameter is rejected rather than handed a node.
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *f(const char *src) {
    Token *t = Tokenize(src);
    return MakeIntLiteral(t ? 1 : 0);
}
int e = f("1 + 2");

int main(void) {
    return e == 1 ? 42 : 1;
}
