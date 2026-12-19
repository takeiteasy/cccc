// CCCC_FLAGS: --testing
// Cursor syntax macros, expanded before the parse.
// clang-format off: it does not understand backtick text.

#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
#include <stddef.h>
#include <string.h>

// Before its registration the name is an ordinary identifier.
int before_registration(void) {
    int swap = 40;
    return swap + 2;
}

[[cccc::comptime(syntax("swap"))]]
Token *swap(TokCursor *c) {
    Token *a = TokExpectIdent(c);
    TokExpectPunct(c, ",");
    Token *b = TokExpectIdent(c);
    TokExpectPunct(c, ";");
    Token *t = Tokenize(Gensym("t"));
    return `{ typeof(${a}) ${t} = ${a}; ${a} = ${b}; ${b} = ${t}; }`;
}

[[cccc::test]]
void swaps_around_a_local_of_any_name(void) {
    AssertEq(before_registration(), 42);
    int t = 1, y = 2;
    swap t, y;
    AssertEq(t, 2);
    AssertEq(y, 1);
}

// `pick a b;` fails after taking `a`; `pick a;` must start over from there.
[[cccc::comptime(syntax("pick"))]]
Token *pick_two(TokCursor *c) {
    Token *a = TokExpectIdent(c);
    TokExpectPunct(c, "+");
    Token *b = TokExpectIdent(c);
    TokExpectPunct(c, ";");
    return `${a} + ${b};`;
}

[[cccc::comptime(syntax("pick"))]]
Token *pick_one(TokCursor *c) {
    Token *a = TokExpectIdent(c);
    TokExpectPunct(c, ";");
    return `${a} * 10;`;
}

[[cccc::comptime(syntax("pick"))]]
Token *pick_never(TokCursor *c) {
    TokError(c, "the first matching case wins");
    return NULL;
}

[[cccc::test]]
void first_matching_case_wins(void) {
    int a = 3, b = 4;
    int two = pick a + b;
    int one = pick a;
    AssertEq(two, 7);
    AssertEq(one, 30);
}

// A non-match abandons the frames of the helper and its local array.
[[cccc::comptime]]
void expect_number(TokCursor *c, int size) {
    char scratch[size];
    scratch[0] = 'x';
    scratch[size - 1] = 0;
    TokExpectPunct(c, "#");
}

[[cccc::comptime(syntax("num"))]]
Token *num_hash(TokCursor *c) {
    expect_number(c, 64);
    return `0`;
}

[[cccc::comptime(syntax("num"))]]
Token *num_plain(TokCursor *c) {
    char   mine[32] = "kept";
    Token *n        = TokNext(c);
    return strcmp(mine, "kept") ? `0` : n;
}

[[cccc::test]]
void non_match_unwinds_cleanly(void) {
    int sum = num 1 + num 2 + num 3 + num 4 + num 5 + num 6 + num 7 + num 8;
    AssertEq(sum, 36);
}

[[cccc::comptime(syntax("twice"))]]
Token *twice(TokCursor *c) {
    Token *body = TokExpectBlock(c);
    return `{ ${body} ${body} }`;
}

[[cccc::comptime(syntax("bump"))]]
Token *bump(TokCursor *c) {
    Token *name = TokExpectIdent(c);
    TokExpectPunct(c, ";");
    return `twice { ${name}++; }`;
}

[[cccc::test]]
void output_is_rescanned(void) {
    int n = 0;
    bump n;
    AssertEq(n, 2);
    twice { twice { bump n; } }
    AssertEq(n, 10);
}

// The use that ends the output reads the source after the outer use.
[[cccc::comptime(syntax("later"))]]
Token *later(TokCursor *c) {
    return `bump`;
}

[[cccc::test]]
void rescan_may_read_following_source(void) {
    int n = 5;
    later n;
    AssertEq(n, 7);
}

[[cccc::comptime(syntax("count"))]]
Token *count(TokCursor *c) {
    Token *list = TokExpectList(c);
    TokCursor *in = TokOpen(list);
    TokExpectPunct(in, "(");
    char left[64] = "";
    while (!TokAtEnd(in))
        strcat(left, TokText(TokNext(in)));
    if (!left[0])
        return `0`;
    left[strlen(left) - 1] = 0;
    char src[96] = "(1 + count (";
    strcat(src, left);
    strcat(src, "))");
    return Tokenize(src);
}

[[cccc::test]]
void recursion_ends(void) {
    int n = count (xxxxxxxxxx);
    AssertEq(n, 10);
}

#define SCALE 100
#define ADD(a, b) ((a) + (b))

[[cccc::comptime(syntax("scaled"))]]
Token *scaled(TokCursor *c) {
    Token *x = TokNext(c);
    return `(NULL == NULL ? ADD(${x}, SCALE) : 0)`;
}

[[cccc::test]]
void output_sees_the_files_macros(void) {
    int n = scaled 2;
    AssertEq(n, 102);
}

[[cccc::comptime(syntax("nothing"))]]
Token *nothing(TokCursor *c) {
    TokExpectPunct(c, ";");
    return NULL;
}

nothing;

[[cccc::test]]
void null_output_is_no_tokens(void) {
    int n = 1;
    nothing;
    if (n)
        nothing; n = 2;
    AssertEq(n, 2);
}

// `lambda(x * 2)` becomes the name of a function hoisted to file scope.
[[cccc::comptime(syntax("lambda"))]]
Token *lambda(TokCursor *c) {
    Token *body = TokExpectList(c);
    Token *name = Tokenize(Gensym("lambda"));
    TokToplevel(`static int ${name}(int x) { return ${body}; }`);
    return name;
}

struct Pair {
    int a, b;
};

int apply(int (*f)(int), int x) {
    return f(x);
}

int (*file_scope_use)(int) = lambda(x - 1);

[[cccc::test]]
void toplevel_hoists_before_the_declaration(void) {
    struct Pair p = {.a = apply(lambda(x * 2), 4), .b = 1};
    AssertEq(p.a, 8);
    AssertEq(apply(lambda(x + SCALE), 1), 101);
    AssertEq(file_scope_use(5), 4);
}

// A hoisted use hoists again, in front of the tokens that name it.
[[cccc::test]]
void hoisted_tokens_are_expanded(void) {
    int (*f)(int) = lambda(apply(lambda(x + 1), x) * 3);
    AssertEq(f(1), 6);
}

// Hoisting from the first declaration after another use.
[[cccc::comptime(syntax("global"))]]
Token *global(TokCursor *c) {
    Token *name = TokExpectIdent(c);
    TokExpectPunct(c, ";");
    Token *get = Tokenize(Gensym("get"));
    TokToplevel(`static int ${get}(void) { return 21; }`);
    return `int (*${name})(void) = ${get};`;
}

global first_get;
global second_get;

[[cccc::test]]
void toplevel_from_file_scope(void) {
    AssertEq(first_get() + second_get(), 42);
}

// The registration follows a `;` that the use before it consumes, and a string
// run that is joined after preprocessing.
const char *joined = "a" "b";
[[cccc::comptime(syntax("one"))]]
Token *one(TokCursor *c) {
    return `1`;
}
nothing;
[[cccc::comptime(syntax("after_use"))]]
Token *after_use(TokCursor *c) {
    return `2`;
}

[[cccc::test]]
void registrations_keep_their_place(void) {
    int a = one, b = after_use;
    AssertEq(a + b, 3);
    AssertEq(strlen(joined), 2);
}

#define LINE_HERE __LINE__

[[cccc::comptime(syntax("here"))]]
Token *here(TokCursor *c) {
    return `LINE_HERE`;
}

[[cccc::comptime(syntax("same"))]]
Token *same(TokCursor *c) {
    return TokNext(c);
}

[[cccc::test]]
void line_numbers_follow_the_source(void) {
    int use = here;
    int want = __LINE__ - 1;
    AssertEq(use, want);
    int kept = same
        __LINE__;
    AssertEq(kept, want + 4);
    const char *s = same "x" "y";
    AssertEq(strcmp(s, "xy"), 0);
}

// In comptime code a trigger is an ordinary identifier.
struct Sized {
    int a, b;
};

[[cccc::comptime]]
int sized_plus(int n) {
    int swap = (int)sizeof(struct Sized) + n;
    return swap;
}

[[cccc::comptime(syntax("sized"))]]
Token *sized(TokCursor *c) {
    return sized_plus(34) == 42 ? `42` : `0`;
}

[[cccc::test]]
void comptime_code_keeps_the_names(void) {
    int n = sized;
    AssertEq(n, 42);
}

// --- Pattern macros ----------------------------------------------------------

[[cccc::comptime(syntax("unless ($cond:expr) $body:block"))]]
Token *unless(Token *cond, Token *body) {
    return `if (!(${cond})) ${body}`;
}

// A pattern case is tried like any other: this one only takes `else` too.
[[cccc::comptime(syntax("check ($cond:expr);"))]]
Token *check_expr(Token *cond) {
    return `{ if (!(${cond})) return -1; }`;
}

int checked(int n) {
    check(n > 0);
    unless(n < 10) { return 10; }
    return n;
}

[[cccc::test]]
void patterns_match_literals_and_captures(void) {
    AssertEq(checked(5), 5);
    AssertEq(checked(12), 10);
    AssertEq(checked(-3), -1);
}

// Parameters are matched by name, not by position.
[[cccc::comptime(syntax("foreach ($x:ident in $coll:expr) $body:block"))]]
Token *foreach(Token *body, Token *coll, Token *x) {
    Token *i = Tokenize(Gensym("i"));
    return ```
        for (int ${i} = 0; ${i} < 3; ${i}++) {
            int ${x} = (${coll})[${i}];
            ${body}
        }
    ```;
}

[[cccc::test]]
void a_word_can_be_a_pattern_literal(void) {
    int xs[] = {1, 2, 3}, sum = 0;
    foreach (v in true ? xs : xs + 1) { sum += v; }
    AssertEq(sum, 6);
}

[[cccc::comptime]]
Token *count_tokens(Token *run) {
    int n = 0;
    for (TokCursor *c = TokOpen(run); !TokAtEnd(c); TokNext(c))
        n++;
    char text[2] = {(char)('0' + n), 0};
    return Tokenize(text);
}

// `$x...` runs to the literal through what an expression would stop at.
[[cccc::comptime(syntax("spread $a... ;"))]]
Token *spread(Token *a) {
    return count_tokens(a);
}

[[cccc::comptime(syntax("choose $a:expr : $b:expr ;"))]]
Token *choose(Token *a, Token *b) {
    return `((${a}) * 100 + (${b}));`;
}

[[cccc::test]]
void runs_end_at_the_next_literal(void) {
    int n = spread a, (b; c) d;
    ;
    AssertEq(n, 4);
    int t = 1;
    int v = choose t ? 2 : 3 : t ? t ? 4 : 5 : 6;
    AssertEq(v, 204);
}

[[cccc::comptime(syntax("kind $x:int ;"))]]
Token *kind_int(Token *x) {
    return `1;`;
}
[[cccc::comptime(syntax("kind $x:float ;"))]]
Token *kind_float(Token *x) {
    return `2;`;
}
[[cccc::comptime(syntax("kind $x:string ;"))]]
Token *kind_string(Token *x) {
    return `3;`;
}
[[cccc::comptime(syntax("kind $x:const ;"))]]
Token *kind_const(Token *x) {
    return `4;`;
}
[[cccc::comptime(syntax("kind $x:ident ;"))]]
Token *kind_ident(Token *x) {
    return `5;`;
}
[[cccc::comptime(syntax("kind $x:list ;"))]]
Token *kind_list(Token *x) {
    return `6;`;
}
[[cccc::comptime(syntax("kind $x:array ;"))]]
Token *kind_array(Token *x) {
    return `7;`;
}
[[cccc::comptime(syntax("kind $x:block ;"))]]
Token *kind_block(Token *x) {
    return `8;`;
}
[[cccc::comptime(syntax("kind $x ;"))]]
Token *kind_other(Token *x) {
    return `9;`;
}

#define HEX 0x1e
[[cccc::test]]
void capture_kinds(void) {
    int k = kind 10;
    AssertEq(k, 1);
    k = kind HEX;
    AssertEq(k, 1);
    k = kind 1e3;
    AssertEq(k, 2);
    k = kind "s";
    AssertEq(k, 3);
    k = kind 'c';
    AssertEq(k, 4);
    k = kind name;
    AssertEq(k, 5);
    k = kind (a, b);
    AssertEq(k, 6);
    k = kind [1];
    AssertEq(k, 7);
    k = kind {x};
    AssertEq(k, 8);
    k = kind return;
    AssertEq(k, 9);
    k = kind +;
    AssertEq(k, 9);
}

// A pattern case, then a cursor case, then a pattern case of one name.
[[cccc::comptime(syntax("mix [$a $b];"))]]
Token *mix_pair(Token *a, Token *b) {
    return `${a} - ${b};`;
}

[[cccc::comptime(syntax("mix"))]]
Token *mix_number(TokCursor *c) {
    Token *n = TokNext(c);
    if (TokKind(n) != TOKEN_NUM)
        TokExpectPunct(c, "#");
    TokExpectPunct(c, ";");
    return `${n} * 2;`;
}

[[cccc::comptime(syntax("mix ;"))]]
Token *mix_nothing(void) {
    return `-1;`;
}

[[cccc::test]]
void pattern_and_cursor_cases_mix(void) {
    int a = mix[10 3];
    int b = mix 21;
    int c = mix;
    AssertEq(a, 7);
    AssertEq(b, 42);
    AssertEq(c, -1);
}

// The run functions the patterns use, from a cursor case.
[[cccc::comptime(syntax("clamp"))]]
Token *clamp(TokCursor *c) {
    TokExpectPunct(c, "(");
    Token *x = TokExpectExpr(c, ",");
    TokExpectPunct(c, ",");
    Token *limit = TokUntil(c, ")");
    TokExpectPunct(c, ")");
    return `((${x}) > (${limit}) ? (${limit}) : (${x}))`;
}

[[cccc::test]]
void cursor_runs(void) {
    int n = clamp(3 + 4, 1 ? 5 : 9);
    AssertEq(n, 5);
}

// A pattern case can hoist.
[[cccc::comptime(syntax("fnof ($body:expr)"))]]
Token *fnof(Token *body) {
    Token *name = Tokenize(Gensym("fnof"));
    TokToplevel(`static int ${name}(int x) { return ${body}; }`);
    return name;
}

[[cccc::test]]
void pattern_cases_hoist(void) {
    AssertEq(apply(fnof(x + 2), 40), 42);
}
