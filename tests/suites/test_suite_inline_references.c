// Suite: a `static inline` function is compiled whoever refers to it. Each
// function here has a single user.
#include <cccc/testing.h>
#include <cccc/reflection.h>

#pragma cccc comptime begin
@comptime Node *CALL(Node *v) { return Quote("called($1)", v); }
@comptime Node *IN_BLOCK(Node *v) { return Quote("(^{ return in_block($1); })()", v); }
@comptime Node *ADDRESS(void) { return Quote("pointed_to"); }
@comptime Node *GLOBAL_ADDRESS(void) { return Quote("global_target"); }
@comptime Node *STATIC_ADDRESS(void) { return Quote("static_target"); }
@comptime Node *INNER(Node *v) { return Quote("innermost($1)", v); }
@comptime Node *OUTER(Node *v) { return Quote("middle($1)", v); }
@comptime Node *CLEANED(Node *v) { return Quote("cleaned($1)", v); }
@comptime Node *BUILT_CALL(Node *v) {
    Node *args[1] = {v};
    return MakeFuncCall(MakeVarRef("built_call"), args, 1);
}
@comptime Node *BUILT_REFERENCE(Node *v) {
    return Quote("$1($2)", MakeVarRef("built_reference"), v);
}
#pragma cccc comptime end

static inline int deeper(int v) { return v + 1; }
static inline int called(int v) { return deeper(v); }
static inline int in_block(int v) { return v + 2; }
static inline int pointed_to(int v) { return v + 3; }
static inline int global_target(int v) { return v + 4; }
static inline int static_target(int v) { return v + 5; }
static inline int innermost(int v) { return v + 6; }
static inline int middle(int v) { return INNER(v); }
static inline int from_block(int v) { return v + 7; }
static inline int cleaned(int v) { return v + 8; }
static inline int built_call(int v) { return v + 9; }
static inline int built_reference(int v) { return v + 10; }

static int seen;
static inline void note(int *v) { seen = CLEANED(*v); }

static int (*global_pointer)(int) = GLOBAL_ADDRESS();

#pragma cccc suite begin "inline_references"

[[cccc::test]]
void test_quoted_references(void) {
    AssertEq(CALL(10), 11);
    AssertEq(IN_BLOCK(10), 12);
    AssertEq(OUTER(10), 16);
    int (*pointer)(int) = ADDRESS();
    AssertEq(pointer(10), 13);
}

[[cccc::test]]
void test_built_references(void) {
    AssertEq(BUILT_CALL(10), 19);
    AssertEq(BUILT_REFERENCE(10), 20);
}

[[cccc::test]]
void test_quoted_initializers(void) {
    static int (*static_pointer)(int) = STATIC_ADDRESS();
    AssertEq(global_pointer(10), 14);
    AssertEq(static_pointer(10), 15);
}

[[cccc::test]]
void test_block(void) {
    AssertEq((^{ return from_block(10); })(), 17);
}

[[cccc::test]]
void test_cleanup(void) {
    {
        @cleanup(note) int v = 10;
        (void)v;
    }
    AssertEq(seen, 18);
}

#pragma cccc suite end
