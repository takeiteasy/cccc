// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: string literal does not match the array's element type
//
// A wide string literal cannot initialize a char array, in braces or not.

int main(void) {
    char a[] = {L"abc"};
    return a[0];
}
