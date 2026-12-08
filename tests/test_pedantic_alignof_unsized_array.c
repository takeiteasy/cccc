// CCCC_FLAGS: -Wpedantic
// CCCC_EXPECT_STDERR: warning: '_Alignof' of an array of unknown size
int main(void) {
    return _Alignof(int[]) == _Alignof(int) ? 42 : 1;
}
