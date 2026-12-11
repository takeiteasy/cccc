// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: :4: int ext\(int\);
// CCCC_EXPECT_STDERR: undefined function in macro bytecode: 'ext'
int ext(int);

[[cccc::comptime]] Node *calls_ext(void) { return MakeIntLiteral(ext(1)); }

int main(void) {
    return calls_ext();
}
