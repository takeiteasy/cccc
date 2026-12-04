// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: mode 'QI' does not apply to this type
typedef float x __attribute__((mode(QI)));

int main(void) {
    return 42;
}
