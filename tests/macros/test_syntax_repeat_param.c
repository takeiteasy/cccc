// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: parameter 'v' must be a 'TokenSeq \*', because the capture repeats

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("m { $( $v:ident ),* }"))]]
Token *m(Token *v) {
    return `0`;
}

int main(void) {
    return m { a };
}
