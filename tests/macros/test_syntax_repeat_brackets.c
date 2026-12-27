// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: unbalanced brackets in the pattern

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("m { $( ( )* }"))]]
Token *m(void) {
    return `0`;
}

int main(void) {
    return m { };
}
