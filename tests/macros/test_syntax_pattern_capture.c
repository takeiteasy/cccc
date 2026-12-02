// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: syntax macro 'm': capture '\$y' has no parameter

[[cccc::comptime(syntax("m $x $y ;"))]]
Token *m(Token *x) {
    return x;
}

int main(void) {
    m 1 2;
    return 0;
}
