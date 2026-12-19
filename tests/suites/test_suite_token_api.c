// CCCC_FLAGS: --testing
// Tokenize and the token cursors, called from comptime functions. Each check
// returns 42, or the number of the first assertion that failed.
// clang-format off: it does not understand backtick text.

#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
#include <string.h>

#define CHECK(n, cond)                                                         \
    if (!(cond))                                                               \
    return MakeIntLiteral(n)

// Appends every token of a list to out, entering groups bracket by bracket.
[[cccc::comptime]]
void spell(Token *list, char *out) {
    TokCursor *c = TokOpen(list);
    while (!TokAtEnd(c)) {
        Token      *t     = TokPeek(c);
        const char *close = TokIs(t, "(")   ? ")"
                            : TokIs(t, "[") ? "]"
                            : TokIs(t, "{") ? "}"
                                            : NULL;
        if (!close) {
            strcat(out, TokText(TokNext(c)));
            strcat(out, " ");
            continue;
        }
        strcat(out, TokText(TokExpectPunct(c, TokText(t))));
        strcat(out, " ");
        spell(TokRest(c), out);
        strcat(out, TokText(TokExpectPunct(c, close)));
        strcat(out, " ");
    }
}

[[cccc::comptime]]
bool spells(Token *list, const char *want) {
    char out[256] = "";
    spell(list, out);
    return strcmp(out, want) == 0;
}

[[cccc::comptime]]
Node *check_kinds(void) {
    TokCursor *c = TokOpen(
        Tokenize("x return true <<= 12 1'000 .5 \"s\" 'c' u8'd' `a b` fmt`z`"));
    TokenClass want[] = {TOKEN_IDENT, TOKEN_KEYWORD, TOKEN_KEYWORD, TOKEN_PUNCT,
                         TOKEN_NUM,   TOKEN_NUM,     TOKEN_NUM,     TOKEN_STR,
                         TOKEN_CHAR,  TOKEN_CHAR,    TOKEN_RAW,     TOKEN_RAW};
    for (int i = 0; i < 12; i++)
        CHECK(i + 1, TokKind(TokNext(c)) == want[i]);
    CHECK(20, TokAtEnd(c));
    CHECK(21, TokNext(c) == NULL);
    CHECK(22, TokPeek(c) == NULL);
    CHECK(23, TokKind(NULL) == TOKEN_EOF);
    CHECK(24, TokText(NULL) == NULL);
    CHECK(25, !TokIs(NULL, "x"));
    return MakeIntLiteral(42);
}

[[cccc::comptime]]
Node *check_text(void) {
    CHECK(1, strcmp(TokText(Tokenize("fmt`a b`")), "fmt`a b`") == 0);
    CHECK(2, TokIs(Tokenize("<<= 1"), "<<="));
    CHECK(3, !TokIs(Tokenize("<<= 1"), "<<"));
    CHECK(4, TokIs(Tokenize("<% %>"), "{"));
    CHECK(5, Tokenize("") == NULL);
    CHECK(6, Tokenize("  // only a comment\n") == NULL);
    CHECK(7, spells(Tokenize("a # b"), "a # b "));
    CHECK(8, TokIs(Tokenize("<%"), "<%"));
    TokExpectPunct(TokOpen(Tokenize("<% %>")), "<%");
    TokExpectPunct(TokOpen(Tokenize("<% %>")), "{");
    return MakeIntLiteral(42);
}

[[cccc::comptime]]
Node *check_trees(void) {
    Token     *list  = Tokenize("(a, [b] {c;}) d");
    TokCursor *c     = TokOpen(list);
    Token     *first = TokPeek(c);
    CHECK(1, spells(first, "( a , [ b ] { c ; } ) "));
    Token *again = TokNext(c);
    CHECK(2, again != first);
    CHECK(3, spells(again, "( a , [ b ] { c ; } ) "));
    CHECK(4, spells(TokNext(c), "d "));
    CHECK(5, TokAtEnd(c));
    // Reading copies leaves the original list alone.
    CHECK(6, spells(list, "( a , [ b ] { c ; } ) d "));
    return MakeIntLiteral(42);
}

[[cccc::comptime]]
Node *check_groups(void) {
    TokCursor *c = TokOpen(Tokenize("(1) {2} [3] (a, b) tail"));
    CHECK(1, spells(TokExpectList(c), "( 1 ) "));
    CHECK(2, spells(TokExpectBlock(c), "{ 2 } "));
    CHECK(3, spells(TokExpectArray(c), "[ 3 ] "));
    CHECK(4, TokIs(TokExpectPunct(c, "("), "("));
    CHECK(5, TokIs(TokNext(c), "a"));
    CHECK(6, spells(TokRest(c), ", b "));
    CHECK(7, TokAtEnd(c));
    CHECK(8, TokNext(c) == NULL);
    CHECK(9, TokRest(c) == NULL);
    TokExpectPunct(c, ")");
    CHECK(10, !TokAtEnd(c));
    CHECK(11, spells(TokRest(c), "tail "));
    CHECK(12, TokAtEnd(c));
    CHECK(13, TokAtEnd(TokOpen(NULL)));
    CHECK(14, TokRest(TokOpen(NULL)) == NULL);
    return MakeIntLiteral(42);
}

[[cccc::comptime]]
Node *check_swap(void) {
    TokCursor *c = TokOpen(Tokenize("x, y; rest"));
    Token     *a = TokExpectIdent(c);
    TokExpectPunct(c, ",");
    Token *b = TokExpectIdent(c);
    TokExpectPunct(c, ";");
    CHECK(1, TokIs(a, "x"));
    CHECK(2, TokIs(b, "y"));
    CHECK(3, spells(TokRest(c), "rest "));
    return MakeIntLiteral(42);
}

[[cccc::comptime]]
Node *trailing_comment(void) {
    CHECK(1, spells(Tokenize("a // c"), "a "));
    CHECK(2, Tokenize("// c") == NULL);
    return MakeIntLiteral(42);
}

// The source tokens of a call site or node come alone, without what follows.
[[cccc::comptime]]
Node *location_tokens(Node *x) {
    CHECK(1, spells(`${CurrentToken()} ;`, "location_tokens ; "));
    CHECK(2, spells(`${TokenFromNode(x)} ;`, "value ; "));
    CHECK(3, spells(`${SyntheticToken("made")} ;`, "made ; "));
    TokCursor *c = TokOpen(TokenFromNode(x));
    TokNext(c);
    CHECK(4, TokAtEnd(c));
    return MakeIntLiteral(42);
}

[[cccc::test]]
void tokenize_ends_in_a_comment(void) {
    AssertEq(trailing_comment(), 42);
}

[[cccc::test]]
void test_kinds(void) {
    AssertEq(check_kinds(), 42);
}

[[cccc::test]]
void test_text(void) {
    AssertEq(check_text(), 42);
}

[[cccc::test]]
void test_trees(void) {
    AssertEq(check_trees(), 42);
}

[[cccc::test]]
void test_groups(void) {
    AssertEq(check_groups(), 42);
}

[[cccc::test]]
void test_swap(void) {
    AssertEq(check_swap(), 42);
}

[[cccc::test]]
void location_tokens_are_single(void) {
    int value = 1;
    AssertEq(location_tokens(value), 42);
}
