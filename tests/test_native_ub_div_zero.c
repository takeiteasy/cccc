// EXPECT_RUNTIME_ERROR
// CCCC_FLAGS: -- -O2
// CCCC_EXPECT_STDOUT: DIVISION BY ZERO
// An integer divide by zero stops the program, in native output on any host.
static volatile int vz;

int main(void) {
    int x = 7;
    return x / vz;
}
