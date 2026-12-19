// CCCC_FLAGS: --testing
// Token quotes in comptime functions. Each check returns 42, or the number of
// the first assertion that failed.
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

#define PICK(a, b) b
#define ZERO       `0`

[[cccc::comptime]]
Node *plain_quote(void) {
    Token *t = `return x <<= 2;`;
    CHECK(1, spells(t, "return x <<= 2 ; "));
    TokCursor *c = TokOpen(t);
    CHECK(2, TokKind(TokNext(c)) == TOKEN_KEYWORD);
    CHECK(3, TokKind(TokNext(c)) == TOKEN_IDENT);
    CHECK(4, TokKind(TokNext(c)) == TOKEN_PUNCT);
    CHECK(5, TokKind(TokNext(c)) == TOKEN_NUM);
    CHECK(6, `` == NULL);
    CHECK(7, spells(```
        if (a)
            b(); // ```, "if ( a ) b ( ) ; "));
    return MakeIntLiteral(42);
}

[[cccc::comptime]]
Node *splices(void) {
    Token *a = Tokenize("a"), *b = Tokenize("b + 1");
    CHECK(1, spells(`x = ${a};`, "x = a ; "));
    CHECK(2, spells(`${a} + ${b} + ${a}`, "a + b + 1 + a "));
    CHECK(3, spells(`${a}${b}`, "a b + 1 "));
    CHECK(4, spells(`${b}`, "b + 1 "));
    CHECK(5, spells(`return ${a}`, "return a "));
    CHECK(6, spells(`x ${(Token *)NULL} y`, "x y "));
    CHECK(7, `${(Token *)NULL}` == NULL);
    CHECK(8, spells(`(${b}) * 2`, "( b + 1 ) * 2 "));

    TokCursor *c = TokOpen(Tokenize("f(1, 2) g"));
    TokNext(c);
    Token *group = TokNext(c);
    CHECK(9, spells(`h${group};`, "h ( 1 , 2 ) ; "));

    Token *twice = `${a} ${a}`;
    TokCursor *t = TokOpen(twice);
    CHECK(10, TokIs(TokNext(t), "a"));
    CHECK(11, TokIs(TokNext(t), "a"));
    CHECK(12, TokAtEnd(t));
    CHECK(13, spells(a, "a "));
    return MakeIntLiteral(42);
}

[[cccc::comptime]]
Node *splice_text(void) {
    Token *x = Tokenize("v");
    TokCursor *c = TokOpen(`"${x}" '$' ${x}`);
    Token *str = TokNext(c);
    CHECK(1, TokKind(str) == TOKEN_STR && TokIs(str, "\"${x}\""));
    CHECK(2, TokKind(TokNext(c)) == TOKEN_CHAR);
    CHECK(3, TokIs(TokNext(c), "v"));
    CHECK(4, spells(`/* ${x} */ a // ${x}`, "a "));
    CHECK(5, spells(`1'000 + ${x} + 2'000`, "1'000 + v + 2'000 "));
    CHECK(6, spells(`\`r ${x}\` ${x}`, "`r ${x}` v "));
    CHECK(7, TokKind(`\`r\``) == TOKEN_RAW);
    return MakeIntLiteral(42);
}

[[cccc::comptime]]
Node *splice_exprs(void) {
    Token *u = Tokenize("u"), *v = Tokenize("v");
    bool   no = false;
    CHECK(1, spells(`${PICK(u, v)}`, "v "));
    CHECK(2, spells(`${no ? u : Tokenize("w{}")}`, "w { } "));
    CHECK(3, spells(```${no ? u : `0 + ${v}`}```, "0 + v "));
    CHECK(4, spells(`${no ? u : \`1\`}`, "1 "));
    CHECK(5, spells(```${(Token *[]){u, v}[1]} ${ /* } */ u }```, "v u "));
    CHECK(6, spells(`${ZERO}`, "0 "));
    CHECK(7, spells(`a ${NULL} ${0} ${nullptr} ${(void *)v}`, "a v "));
    return MakeIntLiteral(42);
}

[[cccc::comptime]]
Node *pieces(void) {
    Token *x = Tokenize("x");
    CHECK(1, spells(`return` `x;`, "return x ; "));
    CHECK(2, spells(`\`q\` ${x}` `${x} // end`
                    `+ ${x}`,
                    "`q` x x + x "));
    CHECK(3, spells(```
        a = ${x};
    ``` `${x}`,
                    "a = x ; x "));
    return MakeIntLiteral(42);
}

[[cccc::test]]
void quotes_make_token_lists(void) {
    AssertEq(plain_quote(), 42);
}

[[cccc::test]]
void splices_insert_lists(void) {
    AssertEq(splices(), 42);
}

[[cccc::test]]
void splice_markers_in_literals_are_text(void) {
    AssertEq(splice_text(), 42);
}

[[cccc::test]]
void splice_expressions_are_c(void) {
    AssertEq(splice_exprs(), 42);
}

[[cccc::test]]
void adjacent_pieces_make_one_quote(void) {
    AssertEq(pieces(), 42);
}
