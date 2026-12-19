// CCCC_FLAGS: --testing
// Readers, and the definitions readers and syntax macros build.
// clang-format off: it does not understand backtick text.

#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
#include <stddef.h>
#include <string.h>

// The text, byte for byte, as a string literal.
[[cccc::comptime(reader("str"))]]
Token *str_reader(const char *text, Reader *r) {
    char src[256];
    int  n   = 0;
    src[n++] = '"';
    for (const char *p = text; *p; p++) {
        unsigned char b = *p;
        src[n++]        = '\\';
        src[n++]        = '0' + (b >> 6);
        src[n++]        = '0' + ((b >> 3) & 7);
        src[n++]        = '0' + (b & 7);
    }
    src[n++] = '"';
    src[n]   = 0;
    return Tokenize(src);
}

// `#x` cannot take backtick text, so the calls go in variables.
[[cccc::test]]
void the_text_arrives_as_written(void) {
    const char *quoted = str`a\n "q" 'c' // x`;
    AssertEq(strcmp(quoted, "a\\n \"q\" 'c' // x"), 0);
    const char *escaped = str`x \` y\\`;
    AssertEq(strcmp(escaped, "x ` y\\\\"), 0);
    const char *empty = str``;
    AssertEq(strlen(empty), 0);
    const char *fenced = str```
        one `two`
        #three
    ```;
    AssertEq(strcmp(fenced, "        one `two`\n        #three\n    "), 0);
}

[[cccc::test]]
void adjacent_pieces_are_one_call(void) {
    const char *joined = str`a` `b`
        ```c```;
    AssertEq(strcmp(joined, "a\nb\nc"), 0);
    // Two calls: their strings are joined.
    const char *two = str`a` str`b`;
    AssertEq(strcmp(two, "ab"), 0);
}

#define SCALE 100

[[cccc::comptime(reader("calc"))]]
Token *calc(const char *text, Reader *r) {
    Token *expr = Tokenize(text);
    return `(${expr})`;
}

[[cccc::test]]
void output_is_expanded(void) {
    int x = 2;
    int n = calc`x + SCALE` * 2;
    AssertEq(n, 204);
}

[[cccc::comptime(syntax("repeat $body:block"))]]
Token *repeat_body(Token *body) {
    return `{ ${body} ${body} }`;
}

[[cccc::comptime(reader("bump"))]]
Token *bump(const char *text, Reader *r) {
    return Tokenize("repeat { n += calc`1 + 1`; }");
}

[[cccc::test]]
void output_is_rescanned(void) {
    int n = 0;
    bump``
    AssertEq(n, 4);
}

// A capture holding a reader call moves into the output with its pieces.
[[cccc::comptime(syntax("same ($x...)"))]]
Token *same(Token *x) {
    return x;
}

[[cccc::test]]
void reader_calls_survive_captures(void) {
    const char *s = same(str`a` `b`);
    AssertEq(strcmp(s, "a\nb"), 0);
}

[[cccc::comptime(reader("fn"))]]
Token *fn_reader(const char *text, Reader *r) {
    Token *name = Tokenize(Gensym("fn"));
    Token *body = Tokenize(text);
    TokToplevel(`static int ${name}(int x) { return ${body}; }`);
    return name;
}

[[cccc::test]]
void readers_hoist(void) {
    int (*f)(int) = fn`x * 3`;
    AssertEq(f(4), 12);
}

typedef struct {
    int a, b;
} Pair;

// Builds `Pair *NAME(void)`: its declaration has to follow the typedef.
[[cccc::comptime(reader("maker"))]]
Token *maker(const char *text, Reader *r) {
    Obj *fn = MakeFunction(text, MakePointer(GetType("Pair")));
    WithFn(fn) {
        FnSetBody(fn, MakeReturn(MakeIntLiteral(0)));
    }
    return NULL;
}

maker`no_pair`;

int from_a_body(void) {
    maker`built_in_a_body`
    return built_in_a_body() == 0;
}

[[cccc::test]]
void readers_build_functions(void) {
    Pair *p = no_pair();
    AssertEq(p == NULL, true);
    AssertEq(from_a_body(), 1);
    p = built_in_a_body();
    AssertEq(p == NULL, true);
}

[[cccc::comptime(syntax("constant $name:ident ($twice:ident) = $value:int ;"))]]
Token *constant(Token *name, Token *twice, Token *value) {
    long long v  = TokText(value)[0] - '0';
    Obj      *fn = MakeFunction(TokText(name), GetType("int"));
    WithFn(fn) {
        FnSetBody(fn, MakeReturn(MakeIntLiteral(v)));
    }
    return `static int ${twice}(void) { return ${name}() * 2; }`;
}

constant seven (fourteen) = 7;

[[cccc::test]]
void syntax_macros_build_functions(void) {
    AssertEq(seven(), 7);
    AssertEq(fourteen(), 14);
}

[[cccc::comptime(reader("answer"))]]
Token *answer(const char *text, Reader *r) {
    return `42`;
}

[[cccc::test]]
void reader_result_in_an_initializer(void) {
    int xs[] = {answer`a`, answer`b`};
    AssertEq(xs[0] + xs[1], 84);
}
