// CCCC_FLAGS: --testing
// Cursor syntax macros, expanded before the parse.
// clang-format off: it does not understand backtick text.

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
