// CCCC_FLAGS: -Wpointer-arith
// CCCC_EXPECT_STDERR: invalid application of 'sizeof' to a function type
// CCCC_EXPECT_STDERR: invalid application of '_Alignof' to a function type

int f(void) {
    return 0;
}

int main(void) {
    return sizeof f == 1 && _Alignof(int(void)) > 0 ? 42 : 0;
}
