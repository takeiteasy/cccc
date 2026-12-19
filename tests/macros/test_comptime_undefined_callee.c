// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: :5: int ext\(int\);
// CCCC_EXPECT_STDERR: undefined function in macro bytecode: 'ext'
#pragma cccc comptime include <cccc/reflection.h>
int ext(int);

[[cccc::comptime]] Node *calls_ext(void) { return MakeIntLiteral(ext(1)); }

int main(void) {
    return calls_ext();
}
