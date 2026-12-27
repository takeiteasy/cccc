// Repetition groups, `$( ... )`, in syntax macro patterns.
#include <cccc/reflection.h>
#include <cccc/testing.h>

// clang-format off
#define STR(...) #__VA_ARGS__

static const char *packed(const char *s, char *to) {
    char *p = to;
    for (; *s; s++)
        if (*s != ' ')
            *p++ = *s;
    *p = 0;
    return to;
}

// Compares all but spaces. A function, because a comma in `{ a, b }` would
// split a macro's arguments.
static void check(const char *got, const char *want) {
    char a[256], b[256];
    AssertStrEq(packed(got, a), packed(want, b));
}

// `<a> <b> ` for a list, `-` for an absent entry
[[cccc::comptime]]
Token *shown(Token *t) {
    return t ? `<${t}>` : `-`;
}

[[cccc::comptime]]
Token *entries(TokenSeq *s) {
    Token *out = NULL;
    for (int i = 0; i < TokSeqLen(s); i++)
        out = `${out} ${shown(TokSeqAt(s, i))}`;
    return out;
}

[[cccc::comptime]]
Token *rows(TokenSeq *s) {
    Token *out = NULL;
    for (int i = 0; i < TokSeqLen(s); i++)
        out = `${out} [${entries(TokSeqSeqAt(s, i))}]`;
    return out;
}

[[cccc::comptime(syntax("names { $( $v:ident ),* }"))]]
Token *names(TokenSeq *v) {
    return `STR(${entries(v)})`;
}

[[cccc::test]]
void separated(void) {
    check(names { a, b, c }, "<a> <b> <c>");
    check(names { a }, "<a>");
    check(names { }, "");
}

[[cccc::comptime(syntax("constants { $( $v:ident $( = $x:expr )? ),* $(,)? }"))]]
Token *constants(TokenSeq *v, TokenSeq *x) {
    return `STR(${entries(v)} : ${entries(x)})`;
}

[[cccc::test]]
void optional_parts_and_a_trailing_comma(void) {
    check(constants { A, B = 1 ? 2 : 3, C }, "<A> <B> <C> : - <1 ? 2 : 3> -");
    check(constants { A = f(1, 2), }, "<A> : <f(1, 2)>");
}

[[cccc::comptime(syntax("total($( $x:expr );+)"))]]
Token *total(TokenSeq *x) {
    Token *sum = `0`;
    for (int i = 0; i < TokSeqLen(x); i++)
        sum = `${sum} + (${TokSeqAt(x, i)})`;
    return `(${sum})`;
}

[[cccc::test]]
void at_least_one(void) {
    AssertEq(total(40), 40);
    AssertEq(total(1; 1 ? 40 : 0; 1), 42);
}

[[cccc::comptime(syntax("trees $( $x )* ;"))]]
Token *trees(TokenSeq *x) {
    return `STR(${entries(x)});`;
}

[[cccc::test]]
void stops_at_the_literal_behind_it(void) {
    const char *s = trees a (b c) + ;
    check(s, "<a> <(b c)> <+>");
    s = trees ;
    check(s, "");
}

[[cccc::comptime(syntax("each $( $x:ident )* in $y:ident"))]]
Token *each(TokenSeq *x, Token *y) {
    return `STR(${entries(x)} : ${y})`;
}

[[cccc::test]]
void stops_at_a_word(void) {
    check(each a b in c, "<a> <b> : c");
}

[[cccc::comptime(syntax("spec $a:ident $( : $b:ident )? $( [ $( $c:int ),* ] )?"))]]
Token *spec(Token *a, Token *b, TokenSeq *c) {
    return `STR(${a} ${shown(b)}${entries(c)})`;
}

[[cccc::test]]
void optional_groups(void) {
    check(spec a, "a -");
    check(spec a : b, "a <b>");
    check(spec a [1, 2], "a - <1> <2>");
    check(spec a : b [], "a <b>");
}

[[cccc::comptime(syntax("matrix { $( $( $x:expr ),+ );* }"))]]
Token *matrix(TokenSeq *x) {
    return `STR(${rows(x)})`;
}

[[cccc::test]]
void lists_of_lists(void) {
    check(matrix { 1, 2; 3 }, "[ <1> <2>] [ <3>]");
    check(matrix { }, "");
}

[[cccc::comptime(syntax("arms { $( case $v:expr : $b:block )* $( else $d:block )? }"))]]
Token *arms(TokenSeq *v, TokenSeq *b, Token *d) {
    return `STR(${entries(v)} : ${entries(b)} : ${shown(d)})`;
}

[[cccc::test]]
void rounds_that_open_with_a_literal(void) {
    check(arms { case 1 : { a; } case y ? 1 : 2 : { b; } else { c; } },
          "<1> <y ? 1 : 2> : <{ a; }> <{ b; }> : <{ c; }>");
    check(arms { else { c; } }, " : : <{ c; }>");
}

[[cccc::comptime(syntax("runs $( $x... , )* end"))]]
Token *runs(TokenSeq *x) {
    return `STR(${entries(x)})`;
}

[[cccc::test]]
void open_ended_runs(void) {
    check(runs 1 2, 3; 4, end, "<1 2> <3; 4>");
}

// A case whose repetition fails leaves the use to the next one.
[[cccc::comptime(syntax("which ($( $x:int ),+)"))]]
Token *which_ints(TokenSeq *x) {
    return `1`;
}

[[cccc::comptime(syntax("which ($( $x:ident ),+)"))]]
Token *which_names(TokenSeq *x) {
    return `2`;
}

[[cccc::comptime(syntax("which ($x...)"))]]
Token *which_other(Token *x) {
    return `3`;
}

[[cccc::test]]
void tries_the_next_case(void) {
    AssertEq(which(1, 2), 1);
    AssertEq(which(a, b), 2);
    AssertEq(which(1, a), 3);
}

// `$` apart from the bracket is itself.
[[cccc::comptime(syntax("cash $ ( $x:int )"))]]
Token *cash(Token *x) {
    return x;
}

[[cccc::test]]
void a_plain_dollar(void) {
    AssertEq(cash $ (42), 42);
}

[[cccc::comptime(syntax("reversed($( $x:expr ),*)"))]]
Token *reversed(TokenSeq *x) {
    TokenSeq *back = TokSeqNew(), *all = TokSeqNew();
    for (int i = TokSeqLen(x) - 1; i >= 0; i--)
        TokSeqAdd(back, TokSeqAt(x, i));
    TokSeqAdd(back, NULL);
    TokSeqAddSeq(all, back);
    TokSeqAddSeq(all, x);
    return `STR(${rows(all)})`;
}

[[cccc::test]]
void lists_a_handler_builds(void) {
    check(reversed(1, 2), "[ <2> <1> -] [ <1> <2>]");
}

// --- In token quotes ---------------------------------------------------------

[[cccc::comptime(syntax("enum_str $name:ident { $( $v:ident $( = $x:expr )? ),* $(,)? }"))]]
Token *enum_str(Token *name, TokenSeq *v, TokenSeq *x) {
    return ```
        enum ${name} { $( ${v} $( = ${x} )? ),* };
        static const char *name_of(enum ${name} e) {
            switch (e) {
                $( case ${v}: return STR(${v}); )*
            }
            return "?";
        }
    ```;
}

enum_str Color { RED, GREEN = 5, BLUE, }

[[cccc::test]]
void a_template_repeats(void) {
    AssertStrEq(name_of(GREEN), "GREEN");
    AssertStrEq(name_of(BLUE), "BLUE");
    AssertEq(BLUE, 6);
}

[[cccc::comptime(syntax("table $n:ident { $( $( $x:expr ),+ );* }"))]]
Token *table(Token *n, TokenSeq *x) {
    return `STR($( ${n} [ $( ${x} ),+ ] )&&*)`;
}

[[cccc::test]]
void nested_groups_and_plain_tokens(void) {
    check(table m { 1, 2; 3 }, "m [ 1, 2 ] && m [ 3 ]");
    check(table m { }, "");
}

[[cccc::comptime(syntax("call $f:ident $( ( $( $a:expr ),* ) )?"))]]
Token *call(Token *f, TokenSeq *a) {
    return `STR(${f} $( with $( ${a} ),* )? : "$( ${a} )*" 1$( + ${a} )*)`;
}

[[cccc::test]]
void an_optional_group_needs_its_values(void) {
    check(call f (1, 2), "f with 1, 2 : \"$( ${a} )*\" 1 + 1 + 2");
    check(call f (), "f : \"$( ${a} )*\" 1");
    check(call f, "f : \"$( ${a} )*\" 1");
}

[[cccc::comptime(syntax("squares($( $x:int ),*)"))]]
Token *squares(TokenSeq *x) {
    TokenSeq *twice = TokSeqNew();
    for (int i = 0; i < TokSeqLen(x); i++)
        TokSeqAdd(twice, `(${TokSeqAt(x, i)} * 2)`);
    return `(0` ` $( + ${x} * ${twice} / 2 )*)`;
}

[[cccc::test]]
void a_computed_list(void) {
    AssertEq(squares(1, 2, 3), 14);
    AssertEq(squares(), 0);
}

[[cccc::comptime(syntax("declare $( $n:ident )*;"))]]
Token *declare(TokenSeq *n) {
    return ```
        $(
            // a ) in a comment, and (brackets) in the group
            int ${n} = (int)(sizeof ")" + (1));
        )*
    ```;
}

[[cccc::test]]
void brackets_inside_a_group(void) {
    declare a b;
    AssertEq(a + b, 6);
}

[[cccc::comptime(syntax("pieces ($( $v:ident ),*) ($( $w:ident ),*)"))]]
Token *pieces(TokenSeq *v, TokenSeq *w) {
    return `STR($( ${v} ),* $( ${v} )* $( ${v} )* $( ${v} )* $( ${v} )*`
           ` : $( ${w} (1) );*)`;
}

[[cccc::test]]
void groups_in_joined_pieces(void) {
    check(pieces (a, b) (c, d), "a, b a b a b a b a b : c (1); d (1)");
}
