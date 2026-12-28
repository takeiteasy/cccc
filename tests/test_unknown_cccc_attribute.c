// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: -Wno-unknown-attributes -Wno-attributes
// CCCC_EXPECT_STDERR: :6:.*pakced
// CCCC_EXPECT_STDERR: error: unknown attribute 'pakced'
// No warning flag turns a misspelled @name off.
struct @pakced P {
    char c;
    int  i;
};

int main(void) {
    return 42;
}
