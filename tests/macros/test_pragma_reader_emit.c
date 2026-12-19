// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: cannot be used in an emit block

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(reader("r"))]]
Token *r(const char *text, Reader *reader) { return NULL; }
#pragma cccc emit begin
#pragma cccc reader r "x"
#pragma cccc emit end
int main(void) { return 42; }
