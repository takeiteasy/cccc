// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: 'may_alias' is not supported

typedef int alias_int __attribute__((may_alias));

int main(void) {
    return 42;
}
