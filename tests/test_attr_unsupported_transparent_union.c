// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: 'transparent_union' is not supported

union U {
    int  *p;
    long *q;
} __attribute__((transparent_union));

int main(void) {
    return 42;
}
