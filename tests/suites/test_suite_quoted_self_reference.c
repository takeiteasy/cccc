// CCCC_FLAGS: --testing
// Quoted code uses structs that name themselves, or each other, by typedef.
#include <cccc/reflection.h>
#include <cccc/testing.h>

typedef struct List List;
struct List { List *next; int value; };

typedef union Any Any;
union Any { Any *link; int value; };

typedef struct Node2 Node2;
typedef int Visit(Node2 *, int);
struct Node2 { Visit *visit; Node2 *kids[2]; int value; };

typedef struct Left Left;
typedef struct Right Right;
struct Left { Right *right; int x; };
struct Right { Left *left; int y; };

// Outer holds an Inner, whose body names Outer.
typedef struct Inner Inner;
typedef struct Outer Outer;
struct Inner { Outer *outer; int x; };
struct Outer { Inner inner; Outer *next; int y; };

// The body is read twice, but declares its enum and struct once.
typedef struct Tagged Tagged;
struct Tagged {
    enum Kind { RED = 1 } kind;
    struct Extra { int e; } extra;
    Tagged *next;
};

// Bodies name the others both by tag and by typedef.
typedef struct East East;
typedef struct West West;
struct East { struct West *west; East *self; int x; };
struct West { East *east; struct East *again; West *self; int y; };

// Chain2 needs Chain0 by value while Chain0 waits for Chain4.
typedef struct Chain0 Chain0;
typedef struct Chain2 Chain2;
typedef struct Chain4 Chain4;
struct Chain0 { Chain0 *self; Chain4 *four; int x; };
struct Chain2 { Chain4 *four; Chain0 zero; };
struct Chain4 { struct Chain0 *zero; int y; };

[[cccc::comptime]] void make(char *name, Node *body) {
    Obj *fn = MakeFunction(name, GetType("int"));
    WithFn(fn) { FnSetBody(fn, body); }
    PublishNode(fn);
}

[[cccc::comptime]] void gen(void) {
    make("use_list", Quote("{ List a = {0, 40}, b = {&a, 2};"
                           "  return b.next->value + b.value"
                           "       + (sizeof(List) != 16); }"));
    make("use_union", Quote("{ Any a = {0}; a.value = 42; return a.value; }"));
    make("use_callback", Quote("{ Visit *v = 0; Node2 n = {v, {0, 0}, 42};"
                               "  return n.value; }"));
    make("use_mutual", Quote("{ Right r = {0, 2}; Left l = {&r, 40};"
                             "  r.left = &l;"
                             "  return r.left->x + l.right->y; }"));
    make("use_by_value", Quote("{ Outer o = {{0, 40}, 0, 2};"
                               "  Inner *i = &o.inner; i->outer = &o;"
                               "  return i->x + i->outer->y; }"));
    make("use_tagged", Quote("{ Tagged t = {RED, {41}, 0};"
                             "  enum Kind k = t.kind; struct Extra e = t.extra;"
                             "  return k + e.e; }"));
    make("use_both_names",
         Quote("{ West w = {0, 0, 0, 2}; East e = {&w, 0, 40}; w.east = &e;"
               "  return w.east->x + e.west->y; }"));
    make("use_chain", Quote("{ Chain4 f = {0, 2}; Chain2 t = {&f, {0, &f, 40}};"
                            "  f.zero = &t.zero;"
                            "  return t.four->zero->x + t.zero.four->y; }"));
}
gen();

[[cccc::comptime]] int walk(void) {
    List a = {0, 40}, b = {&a, 2};
    return b.next->value + b.value;
}
[[cccc::comptime]] Node *walked(void) { return MakeIntLiteral(walk()); }

#pragma cccc suite begin "quoted_self_reference"

[[cccc::test]] void list(void) { AssertEq(use_list(), 42); }
[[cccc::test]] void union_member(void) { AssertEq(use_union(), 42); }
[[cccc::test]] void callback(void) { AssertEq(use_callback(), 42); }
[[cccc::test]] void mutual(void) { AssertEq(use_mutual(), 42); }
[[cccc::test]] void by_value(void) { AssertEq(use_by_value(), 42); }
[[cccc::test]] void both_names(void) { AssertEq(use_both_names(), 42); }
[[cccc::test]] void chain(void) { AssertEq(use_chain(), 42); }
[[cccc::test]] void tagged(void) { AssertEq(use_tagged(), 42); }
[[cccc::test]] void comptime_body(void) { AssertEq(walked(), 42); }

#pragma cccc suite end
