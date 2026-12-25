// CCCC_FLAGS: -Wreturn-type
// CCCC_EXPECT_STDERR: ^1 warning generated
// CCCC_EXPECT_STDERR: int sometimes
// CCCC_REJECT_STDERR: int always
#include <cccc/reflection.h>
[[cccc::comptime]] Node *give(Node *value) { return Quote("return $1;", value); }
int always(void) { give(42); }
int sometimes(int c) { if (c) { give(1); } }
int main(void) { return always(); }
