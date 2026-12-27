// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: token quote: bad splice offsets
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *probe(void) {
    __builtin_tok_quote_groups("a", (int[]){900000}, (void *[]){`b`},
                               (const char *[]){"b"}, 1, (int[]){0, 1, '*'},
                               (const char *[]){""}, 1);
    return MakeIntLiteral(1);
}

int main(void) {
    return probe();
}
