// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_reader_output_error\.c:13:
// CCCC_EXPECT_STDERR: undefined variable 'nowhere'
// CCCC_EXPECT_STDERR: in reader 'bad' at .*test_reader_output_error\.c:13:.*\(defined at .*test_reader_output_error\.c:7\)

[[cccc::comptime(reader("bad"))]]
Token *bad(const char *text, Reader *r) {
    return `nowhere`;
}

int main(void) {
    // An error in the output points at the call.
    return bad``;
}
