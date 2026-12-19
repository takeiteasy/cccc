// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: 'nowhere.txt' file not found

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(reader("r"))]]
Token *r(const char *text, Reader *reader) { return NULL; }
#pragma cccc reader r "nowhere.txt"
int main(void) { return 42; }
