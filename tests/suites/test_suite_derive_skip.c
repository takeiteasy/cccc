// @skip: a member left out of some generated functions, or of all.
#include <cccc/constructors.h>
#include <cccc/derive.h>
#include <cccc/testing.h>

@hashable
@compare
@dump
@text
@json
@lifecycle
typedef struct Node {
    int          id;
    int          cache @skip = 7;
    struct Node *prev @skip;
    char        *note @owned @skip;
    int          seen @skip("json", "equals");
    int          line @skip("dump") @skip("clone");
} Node;

@test void skipped_everywhere(void) {
    Node before = {0};
    Node a      = {1, 2, &before, strdup("x"), 5, 6};
    Node b      = {1, 3, 0, 0, 9, 6}, c;
    AssertTrue(a == b && a.hash() == b.hash() && !(a < b) && !(b < a));
    b.line = 7;
    AssertTrue(a != b && a < b);

    char text[64];
    a.to_json(text, sizeof text);
    AssertStrEq(text, "{\"id\":1,\"line\":6}");
    AssertEq(Node.from_json(text, &c), 0);
    AssertTrue(c.id == 1 && c.cache == 7 && !c.prev && !c.note && c.line == 6);

    a.to_string(text, sizeof text);
    AssertStrEq(text, "Node { id = 1, seen = 5 }");
    AssertEq(Node.from_string(text, &c), 0);
    AssertTrue(c.cache == 7 && c.seen == 5 && !c.line);

    // The copy has nothing of a skipped member; destroy frees it.
    AssertEq(a.clone(&c), 0);
    AssertTrue(c.id == 1 && !c.cache && !c.prev && !c.note && c.seen == 5 &&
               !c.line);
    c.destroy();
    a.destroy();
    AssertTrue(!a.note);
}

// What no generator can handle, all with one mark.
@hashable
@dump
@json
@clone
@destroy
typedef struct {
    int         id;
    _Atomic int uses @skip;
    void       *any @skip;
    union { int i; float f; } either @skip;
    union { int as_int @skip; float as_float @skip; };
} Odd;

@test void refused_members(void) {
    Odd a = {.id = 1, .as_int = 4, .any = &a}, b;
    AssertEq(a.clone(&b), 0);
    AssertTrue(a == b && !b.any && !b.as_int);
}
