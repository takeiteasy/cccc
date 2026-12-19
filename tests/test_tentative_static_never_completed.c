// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: error: 'v' has a type that is never completed
static struct S v;
int main(void) {
    return 42;
}
