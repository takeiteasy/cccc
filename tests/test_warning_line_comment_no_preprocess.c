// CCCC_FLAGS: -fno-preprocess --std=c89 -Wpedantic
// CCCC_EXPECT_STDERR: 1 warning generated
int main(void) {
    return 42;
}
