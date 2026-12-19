// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: needs the directive form

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(reader("r"))]]
Token *r(const char *text, Reader *reader) { return NULL; }
_Pragma("cccc reader r \"x\"")
int main(void) { return 42; }
