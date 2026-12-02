// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: syntax\(\.\.\.\) must start with a name
// The pattern starts with the trigger.

[[cccc::comptime(syntax("$x"))]]
Token *f(TokCursor *c) {
    return NULL;
}

int main(void) {
    return 0;
}
