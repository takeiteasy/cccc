// CCCC_FLAGS: -Wint-conversion
// CCCC_EXPECT_STDERR: incompatible integer to pointer conversion
// CCCC_EXPECT_STDERR: ^1 warning generated\.
//
// A value under a range designator is converted, and warned about, once.

int main(void) {
    int *p[3] = {[0 ... 2] = 5};
    return p[0] == p[2] ? 42 : 1;
}
