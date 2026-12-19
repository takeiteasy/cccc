// CCCC_FLAGS: -Wall
// CCCC_EXPECT_STDERR: pointer targets differ in signedness
// CCCC_REJECT_STDERR: error:
int main(void) {
    char         c  = 0;
    char        *cp = &c;
    signed char *sp = cp;
    return sp ? 42 : 1;
}
