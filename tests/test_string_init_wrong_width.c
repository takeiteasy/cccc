// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: string literal does not match the array's element type
//
// A narrow string literal cannot initialize an array of wider elements.

int main(void) {
    int a[] = "abc";
    return a[0];
}
