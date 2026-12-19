// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_emit_url_include_error\.c:5:
// CCCC_EXPECT_STDERR: error: a URL #include cannot be in an emit block
#pragma cccc emit begin
#include "https://127.0.0.1:1/never_fetched.h"
#pragma cccc emit end
int main(void) { return 42; }
