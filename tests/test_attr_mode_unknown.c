// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: mode 'ZZ' is not supported
typedef int x __attribute__((mode(ZZ)));

int main(void) {
    return 42;
}
