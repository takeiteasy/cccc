// Attributes on a function itself: their arguments can name its parameters, and
// comptime code reads them with FnHasAttr, FnAttrArgCount and FnAttrArg.
#include <cccc/reflection.h>
#include <cccc/testing.h>

struct view {
    int *p;
};

[[cccc::comptime]] int runs = 0;
[[cccc::comptime]] int sum = 0;

[[cccc::comptime(attribute("points"))]] void points(AttrTarget *t, Node *to,
                                                    ...) {
    if (AttrTargetKind(t) != ATTR_TARGET_FUNCTION)
        MacroErrorAt(to, "@points is for functions");
    runs++;
    sum = sum * 10 + NodeParamIndex(to);
}
[[cccc::comptime(attribute("mark"))]] void mark(AttrTarget *t, ...) {
}

typedef struct view maker(int *only);

@points(b) struct view before(int *a, int *b);
struct view after(int *a, int *b) @points(b);
@points(b) struct view before(int *a, int *b) {
    (void)a;
    return (struct view){b};
}
@points(only) maker by_typedef;
@points(z) int (*nested(int y, int z))(int inner);
@points(d, 7) static int defined(int a, int b, int c, int d) {
    return a + b + c + d;
}
@mark int marked(int a);
@mark(1 + 1) int marked(int a);
int plain(int a);

[[cccc::comptime]] Node *runs_and_sum(void) {
    return MakeIntLiteral(runs * 1000000 + sum);
}
[[cccc::comptime]] Node *index_of(Node *name) {
    return MakeIntLiteral(NodeParamIndex(
        FnAttrArg(FindGlobal(StringLiteralValue(name)), "points", 0)));
}
[[cccc::comptime]] Node *args_of(Node *name, Node *attr) {
    return MakeIntLiteral(FnAttrArgCount(FindGlobal(StringLiteralValue(name)),
                                         StringLiteralValue(attr)));
}
[[cccc::comptime]] Node *has(Node *name, Node *attr) {
    return MakeIntLiteral(FnHasAttr(FindGlobal(StringLiteralValue(name)),
                                    StringLiteralValue(attr)));
}
[[cccc::comptime]] Node *past_the_end(void) {
    Obj *fn = FindGlobal("defined");
    return MakeIntLiteral(FnAttrArg(fn, "points", 2) == NULL &&
                          FnAttrArg(fn, "points", -1) == NULL &&
                          FnAttrArg(fn, "none", 0) == NULL);
}

[[cccc::test]]
void test_handlers_see_parameters(void) {
    // before, after, before again, by_typedef, nested, defined
    AssertEq(runs_and_sum(), 6000000 + 111013);
}

[[cccc::test]]
void test_readers(void) {
    AssertEq(index_of("before"), 1);
    AssertEq(index_of("after"), 1);
    AssertEq(index_of("by_typedef"), 0);
    AssertEq(index_of("defined"), 3);
    AssertEq(args_of("before", "points"), 1);
    AssertEq(args_of("defined", "points"), 2);
    AssertEq(args_of("marked", "mark"), 0);
    AssertEq(args_of("plain", "mark"), -1);
    AssertEq(has("marked", "mark"), 1);
    AssertEq(has("plain", "mark"), 0);
    AssertTrue(past_the_end());
    int x = 5;
    AssertEq(*before(&x, &x).p + defined(1, 2, 3, 4), 15);
}

[[cccc::test]]
void test_nested_function(void) {
    @mark(j)
    int inner(int i, int j) {
        return i * j;
    }
    AssertEq(inner(6, 7), 42);
}

// ---- Nodes that comptime code builds have a type ---------------------------

struct outer {
    struct view v;
    struct {
        long wide;
    };
};

struct outer *shape;

[[cccc::comptime]] Node *built_types(void) {
    Node *p = MakeVarRef("shape"), *whole = MakeUnary(NK_DEREF, p);
    Node *v = MakeMember(whole, "v");
    return MakeIntLiteral(TypeKind(NodeType(whole)) == TK_STRUCT &&
                          TypeKind(NodeType(MakeMember(v, "p"))) == TK_PTR &&
                          TypeKind(NodeType(MakeMember(whole, "wide"))) ==
                              TK_LONG);
}
[[cccc::test]]
void test_built_nodes_have_types(void) {
    AssertTrue(built_types());
}
