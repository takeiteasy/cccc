// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: error: int is too big
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
static_assert(sizeof(int) == 1, "int is too big");
#pragma cccc comptime end

[[cccc::comptime]] Node *zero(void) { return MakeIntLiteral(0); }

int main(void) {
    return zero() + 42;
}
