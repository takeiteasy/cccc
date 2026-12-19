// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: invalid storage class for function 'g'

_Thread_local int g(void) {
    return 0;
}

int main(void) {
    return 42;
}
