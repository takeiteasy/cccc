// CCCC_FLAGS: --testing
// GetType, FindType and TypeExists with a tag keyword.

#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
struct Pair {
    int a, b;
};
union Value {
    int  i;
    char c;
};
enum Color { RED, GREEN };

struct Clash {
    int a, b, c;
};
typedef char Clash;

[[cccc::comptime]]
void make_get(void) {
    Obj *fn = MakeFunction("get_pair", MakePointer(GetType("struct Pair")));
    FnAddParam(fn, "p", MakePointer(GetType(" struct\tPair")));
    WithFn(fn) {
        FnSetBody(fn, Quote("return $1;", MakeParamRef(fn, "p")));
    }
    PublishNode(fn);
}
make_get();

[[cccc::comptime]]
Node *size_of(Node *name) {
    return MakeIntLiteral((int)TypeSize(GetType(StringLiteralValue(name))));
}

[[cccc::comptime]]
Node *exists(Node *name) {
    return MakeIntLiteral(TypeExists(StringLiteralValue(name)));
}

[[cccc::test]]
void file_scope_call_names_a_runtime_struct(void) {
    struct Pair pair = {40, 2};
    struct Pair *p = get_pair(&pair);
    AssertEq(p->a + p->b, 42);
}

[[cccc::test]]
void keyword_selects_the_tag(void) {
    AssertEq(size_of("struct Pair"), (int)sizeof(struct Pair));
    AssertEq(size_of("union Value"), (int)sizeof(union Value));
    AssertEq(size_of("enum Color"), (int)sizeof(enum Color));
    AssertEq(size_of("struct Clash"), (int)sizeof(struct Clash));
}

[[cccc::test]]
void keyword_of_another_kind_is_a_miss(void) {
    AssertEq(exists("struct Pair"), 1);
    AssertEq(exists("union Pair"), 0);
    AssertEq(exists("enum Pair"), 0);
    AssertEq(exists("struct Missing"), 0);
    AssertEq(exists("structPair"), 0);
}
