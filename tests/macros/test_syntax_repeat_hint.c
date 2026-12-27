// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: expected ',' or '\}' \('\$v' is one token or group; use \$v:expr or \$v\.\.\. for more\)

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("m { $( $v ),* }"))]]
Token *m(TokenSeq *v) {
    return `0`;
}

int main(void) {
    return m { a + b };
}
