// CCCC_FLAGS: --testing
// Pragma handlers, run before the parse.
// clang-format off: it does not understand backtick text.

#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
#include "pragma_handlers.h"

// `#pragma demo define NAME value`
[[cccc::comptime(pragma("demo", "define"))]]
Token *define_global(TokCursor *args) {
    Token *name  = TokExpectIdent(args);
    Token *value = TokRest(args);
    return `int ${name} = ${value};`;
}

[[cccc::comptime(pragma("demo", "bump"))]]
Token *bump(TokCursor *args) {
    Token *name = TokExpectIdent(args);
    return `${name}++;`;
}

// With one name the namespace is `cccc`.
[[cccc::comptime(pragma("nothing"))]]
Token *nothing(TokCursor *args) {
    return NULL;
}

[[cccc::comptime(pragma("demo", "twice"))]]
Token *twice(TokCursor *args, Token *body) {
    return `${body} ${body}`;
}

[[cccc::comptime(pragma("demo", "count"))]]
Token *count(TokCursor *args, Token *body) {
    Token *name = TokExpectIdent(args);
    Token *n    = `0`;
    if (body)
        for (TokCursor *c = TokOpen(body); !TokAtEnd(c); TokNext(c))
            n = `${n} + 1`;
    return `int ${name} = ${n};`;
}

// A handler may use the pragma operator to reach another one.
[[cccc::comptime(pragma("demo", "bump_twice"))]]
Token *bump_twice(TokCursor *args) {
    Token *name = TokExpectIdent(args);
    return `_Pragma("demo bump counter") ${name}++;`;
}

[[cccc::comptime(pragma("demo", "hoist"))]]
Token *hoist(TokCursor *args) {
    Token *name = TokExpectIdent(args);
    TokToplevel(`static int hoisted_value = 7;`);
    return `${name} = hoisted_value;`;
}

#define SEVEN 7
#pragma demo define from_pragma SEVEN * 6
#pragma cccc nothing at all
_Pragma("demo define from_operator 42")

#pragma demo count begin empty_body
#pragma demo count end

#pragma demo twice begin
extern int repeated;
#pragma demo twice end
int repeated;

int counter;

[[cccc::test]]
void line_form_at_file_scope(void) {
    AssertEq(from_pragma, 42);
    AssertEq(from_operator, 42);
    AssertEq(from_header_pragma(), 42);
    AssertEq(empty_body, 0);
}

[[cccc::test]]
void line_form_in_a_body(void) {
    int n = 0;
#pragma demo bump n
    _Pragma("demo bump n")
    AssertEq(n, 2);
}

[[cccc::test]]
void block_form_replaces_the_body(void) {
    int n = 0;
#pragma demo twice begin
    n++;
#pragma demo twice end
    AssertEq(n, 2);
}

[[cccc::test]]
void blocks_nest_and_hold_line_pragmas(void) {
    int n = 0;
#pragma demo twice begin
#pragma demo twice begin
#pragma demo bump n
#pragma demo twice end
#pragma demo twice end
    AssertEq(n, 4);
}

[[cccc::test]]
void output_is_rescanned_and_hoisted(void) {
    int local = 0;
#pragma demo bump_twice local
    AssertEq(counter, 1);
    AssertEq(local, 1);
#pragma demo hoist local
    AssertEq(local, 7);
}
