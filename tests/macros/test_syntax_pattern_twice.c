// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: syntax macro 'm': '\$x' is captured twice

[[cccc::comptime(syntax("m $x + $x:int"))]]
Token *m(Token *x) {
    return x;
}

int main(void) {
    return 0;
}
