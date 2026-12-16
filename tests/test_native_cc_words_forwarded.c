// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: -o build/test_native_cc_words_forwarded -- -lcccc_no_such_lib
// CCCC_EXPECT_STDERR: cccc_no_such_lib
//
// Words after -- reach the host linker verbatim: a library that does not exist
// makes the link fail naming it.

int main(void) {
    return 42;
}
