// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: -fms-extensions
// CCCC_EXPECT_STDERR: error: field has incomplete type
struct W {
    struct W;
    int x;
};
int main(void) {
    return 42;
}
