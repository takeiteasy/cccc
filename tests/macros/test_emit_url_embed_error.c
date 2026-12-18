// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_emit_url_embed_error\.c:6:
// CCCC_EXPECT_STDERR: error: a URL #embed cannot be in an emit block
#pragma cccc emit begin
const unsigned char data[] = {
#embed "https://127.0.0.1:1/never_fetched.bin"
};
#pragma cccc emit end
int main(void) { return 42; }
