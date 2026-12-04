// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: cannot use the 'GCC' namespace

[[cccc::comptime(pragma("GCC", "x"))]]
Token *f(TokCursor *args) { return NULL; }
int main(void) { return 42; }
