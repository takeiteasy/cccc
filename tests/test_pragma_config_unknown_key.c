// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: unknown option 'frobnicate'
#pragma cccc config(frobnicate = 1)

int main(void) {
    return 42;
}
