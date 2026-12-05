// CCCC_FLAGS: -Wall
// CCCC_EXPECT_STDERR: pointer targets differ in signedness
// CCCC_REJECT_STDERR: error:
int main(void) {
    int       x = 0;
    unsigned *p = &x;
    return p ? 42 : 1;
}
