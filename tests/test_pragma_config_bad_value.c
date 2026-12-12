// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: 'safety' requires an integer value 0\.\.3
// safety accepts 0..3 only.
#pragma cccc config(safety = 9)

int main(void) {
    return 42;
}
