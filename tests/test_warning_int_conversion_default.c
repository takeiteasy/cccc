// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: integer to pointer conversion.*\[-Wint-conversion\]
//
// An error without any -W option, file-scope initializers included.

int *p = 5;

int main(void) {
    return 42;
}
