// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: block needs '#pragma cccc end'

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(reader("r"))]]
Token *r(const char *text, Reader *reader) { return NULL; }
#pragma cccc reader r
int main(void) { return 42; }
