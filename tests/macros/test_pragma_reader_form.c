// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: expected '#pragma cccc reader NAME

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(reader("r"))]]
Token *r(const char *text, Reader *reader) { return NULL; }
#pragma cccc reader r extra
int main(void) { return 42; }
