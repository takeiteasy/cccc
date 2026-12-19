// EXPECT_COMPILE_ERROR
// Recursive macro expansion should report a compiler error, not crash.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *recurse_forever(void) {
    return Quote("recurse_forever()");
}

int main(void) {
    return recurse_forever();
}
