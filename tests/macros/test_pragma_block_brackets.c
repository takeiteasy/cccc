// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: balanced brackets

[[cccc::comptime(pragma("t", "block"))]]
Token *block(TokCursor *args, Token *body) { return NULL; }
void f(void) {
#pragma t block begin
}
#pragma t block end
int main(void) { return 42; }
