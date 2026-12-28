// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: :6:.*nope
// CCCC_EXPECT_STDERR: error: unknown attribute 'nope'
// CCCC_REJECT_STDERR: undeclared|undefined function
#include <cccc/reflection.h>
static int four(void) @nope { return 4; }

@comptime Node *total(void) {
    return MakeIntLiteral(four());
}

int main(void) {
    return total();
}
