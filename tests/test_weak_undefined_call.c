// Calling a weak symbol nothing defines fails when reached, not when compiled.
// EXPECT_RUNTIME_ERROR
// CCCC_EXPECT_STDERR: null function pointer
// CCCC_NATIVE_SKIP: the host linker decides what a missing weak symbol is
extern int missing(void) __attribute__((weak));

int main(void) {
    return missing();
}
