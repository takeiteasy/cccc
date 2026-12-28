// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: keyed arguments cannot follow a \$@ splice

#include <cccc/arguments.h>
#include <cccc/reflection.h>

int f(int a, int b, int c);

[[cccc::comptime]] Node *call(void) {
    Node *items[] = {Quote("1"), Quote("2")};
    return Quote("f($@1, .c = 4)", NodeList(items, 2));
}

int main(void) {
    return call();
}
