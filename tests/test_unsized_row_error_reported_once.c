// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: undefined variable 'nope'
// CCCC_EXPECT_STDERR: ^1 error generated
//
// The same, for rows initialized without braces.

int main(void) {
    int a[][2] = {1, nope};
    return a[0][0];
}
