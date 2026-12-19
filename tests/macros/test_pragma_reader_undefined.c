// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: reader 'nope' is not defined

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(reader("r"))]]
Token *r(const char *text, Reader *reader) { return NULL; }
#pragma cccc reader nope
#pragma cccc end
int main(void) { return 42; }
