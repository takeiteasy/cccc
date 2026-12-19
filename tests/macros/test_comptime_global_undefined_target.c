// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: :8: +static int \(\*p\)\(int\) = ext;
// CCCC_EXPECT_STDERR: undefined macro function global relocation target: ext
#pragma cccc comptime include <cccc/reflection.h>
int ext(int);

[[cccc::comptime]] Node *takes_ext(void) {
    static int (*p)(int) = ext;
    return MakeIntLiteral(p != 0);
}

int main(void) {
    return takes_ext();
}
