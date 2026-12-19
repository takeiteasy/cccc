// CCCC_FLAGS: --testing
// Comptime lookups of runtime declarations around syntax macro uses.
// clang-format off: it does not understand backtick text.

// Declarations that use a trigger name before it is registered.
#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
typedef struct {
    int forty;
} UsesTheName;

static int twice(int v) {
    int forty = v;
    return forty * 2;
}

[[cccc::comptime(syntax("forty"))]]
Token *forty(TokCursor *c) {
    return `40`;
}

[[cccc::comptime(syntax("type_exists"))]]
Token *type_exists(TokCursor *c) {
    Token *name = TokExpectIdent(c);
    return TypeExists(TokText(name)) ? `1` : `0`;
}

[[cccc::comptime(syntax("global_exists"))]]
Token *global_exists(TokCursor *c) {
    Token *name = TokExpectIdent(c);
    return FindGlobal(TokText(name)) != NULL ? `1` : `0`;
}

[[cccc::comptime(syntax("constant_count"))]]
Token *constant_count(TokCursor *c) {
    Token *name = TokExpectIdent(c);
    Type  *type = GetType(TokText(name));
    return type && EnumCount(type) == 2 ? `2` : `0`;
}

[[cccc::comptime(syntax("call_twice"))]]
Token *call_twice(TokCursor *c) {
    return twice(21) == 42 ? `42` : `0`;
}

[[cccc::test]]
void declarations_that_only_use_the_name_are_visible(void) {
    AssertEq(type_exists UsesTheName, 1);
    AssertEq(call_twice, 42);
}

[[cccc::comptime(syntax("two_types"))]]
Token *two_types(TokCursor *c) {
    Token *a = TokExpectIdent(c);
    Token *b = TokExpectIdent(c);
    TokExpectPunct(c, ";");
    return `typedef int ${a}; typedef long ${b};`;
}

two_types First Second;

typedef int Sized[forty];
typedef enum { LOW = forty, HIGH } Level;
int sized_param(int v[forty]);
int body_uses(void) { return forty; }

[[cccc::test]]
void expanded_declarations_are_visible(void) {
    AssertEq(type_exists First, 1);
    AssertEq(type_exists Second, 1);
    AssertEq(type_exists Sized, 1);
    AssertEq(constant_count Level, 2);
    AssertEq(global_exists sized_param, 1);
    AssertEq(global_exists body_uses, 1);
    AssertEq(body_uses(), 40);
}

[[cccc::comptime(syntax("nothing"))]]
Token *nothing(TokCursor *c) {
    return NULL;
}

// The declaration scan sees no ';' between the use and the typedef.
nothing
typedef int AfterNothing;

[[cccc::comptime(syntax("hoisting"))]]
Token *hoisting(TokCursor *c) {
    // Comptime code cannot parse the second one.
    TokToplevel(`typedef int Hoisted; int *pointer = &runtime_object;`);
    return `0`;
}

int runtime_object;
typedef int BeforeTheHoist;
int holds_the_hoist = hoisting;

[[cccc::test]]
void hoisted_and_neighbouring_declarations_are_visible(void) {
    AssertEq(type_exists AfterNothing, 1);
    AssertEq(type_exists BeforeTheHoist, 1);
    AssertEq(type_exists Hoisted, 1);
    AssertEq(holds_the_hoist, 0);
}

[[cccc::comptime(reader("expr"))]]
Token *expr_reader(const char *text, Reader *r) {
    return Tokenize(text);
}

typedef int FromAReader[expr`4`];

[[cccc::test]]
void declarations_using_a_reader_are_visible(void) {
    AssertEq(type_exists FromAReader, 1);
}
