// CCCC_FLAGS: --testing
// Suite: bare words as attribute arguments, and telling written casts apart.

#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime include <string.h>

// 1 for the word, 2 for any other single argument, 3 for two.
[[cccc::comptime(attribute("limit"), words("unknown", "none"))]] void
limit(AttrTarget *target, Node *first, ...) {
    if (AttrTargetKind(target) != ATTR_TARGET_GLOBAL)
        return;
    const char *word = StringLiteralValue(first);
    if (strcmp(word, "unknown") && strcmp(word, "none"))
        MacroErrorAt(0, "unexpected argument");
}

[[cccc::comptime(attribute("other"), words("unknown"))]] void
other(AttrTarget *target, Node *word) {
    if (strcmp(StringLiteralValue(word), "unknown"))
        MacroErrorAt(0, "unexpected argument");
}

int *a @limit(unknown);
int *b @limit(none);
int *c @other(unknown);
int *d @limit(unknown);
extern int *d @limit(unknown);

int *takes(int *p @limit(unknown));
int *takes(int *p @limit(unknown)) { return p; }

// Counts the casts in a function, written ones apart from the rest.
[[cccc::comptime]] int casts(Node *node, int written) {
    int n = 0;
    if (NodeKind(node) == NK_CAST)
        n = NodeIsExplicitCast(node) == written;
    for (int i = 0; i < NodeChildCount(node); i++)
        n += casts(NodeChildAt(node, i), written);
    return n;
}

long converted(int x) {
    long a = (long)x;
    long b = x;
    return a + b;
}

[[cccc::comptime]] Node *written_casts(void) {
    return MakeIntLiteral(casts(FnBody(FindGlobal("converted")), 1));
}
[[cccc::comptime]] Node *has_implicit_casts(void) {
    return MakeIntLiteral(casts(FnBody(FindGlobal("converted")), 0) > 0);
}

[[cccc::test]]
void test_bare_words(void) {
    int x = 1;
    AssertEq(*takes(&x), 1);
    AssertEq(converted(21), 42);
}

[[cccc::test]]
void test_written_casts(void) {
    AssertEq(written_casts(), 1);
    AssertEq(has_implicit_casts(), 1);
}
