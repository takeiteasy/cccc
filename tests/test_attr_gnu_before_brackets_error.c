// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: expected ','
// Only `[[...]]` may stand between a name and its brackets.
int main(void) {
    int a __attribute__((unused)) [3];
    return 0;
}
