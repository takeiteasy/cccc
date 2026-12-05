// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: '__auto_type' infers a different type here
__auto_type a = 1, b = 2.0;

int main(void) {
    return a;
}
