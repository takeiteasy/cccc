// Words as prefix operators, and the same words as ordinary names.
#include <cccc/operators.h>
#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>

// Declared before the operator, as in a C header.
struct twice { int twice; };
typedef struct { int thrice; int (*call)(int); } Names;

[[cccc::operator("twice", prefix)]]
static int twice_int(int n) { return n * 2; }

[[cccc::comptime(operator("thrice", prefix))]]
Node *thrice_of(Node *n) { return Quote("($1 * 3)", n); }

[[cccc::test]]
void test_uses(void) {
    int x = 7;
    AssertEq(twice x, 14);
    AssertEq(twice(x + 1), 16);
    AssertEq(twice x + 1, 15);
    AssertEq(twice twice x, 28);
    AssertEq(twice -x, -14);
    AssertEq(-twice x, -14);
    AssertEq(thrice x, 21);
    AssertEq(thrice twice x, 42);
    AssertEq((int)sizeof twice x, 4);
    AssertEq(x ? twice x : 0, 14);
}

static int hidden_by_parameter(int twice) { return twice; }
static int hidden_by_prototype(int, int thrice);
static int hidden_by_prototype(int a, int thrice) { return a - thrice; }

[[cccc::test]]
void test_hidden(void) {
    int x = 1;
    AssertEq(hidden_by_parameter(3), 3);
    AssertEq(hidden_by_prototype(5, 2), 3);
    {
        int twice = 9;
        AssertEq(twice, 9);
        AssertEq(twice + 1, 10);
        AssertEq(twice * x, 9);
    }
    AssertEq(twice x, 2);
    {
        enum { thrice = 4 };
        int a[thrice] = {[thrice - 1] = 1};
        AssertEq(a[3] + thrice, 5);
    }
    {
        typedef long twice;
        AssertEq((int)sizeof(twice), (int)sizeof(long));
        twice n = 3;
        AssertEq((int)n, 3);
    }
    {
#define thrice 8
        AssertEq(thrice, 8);
#undef thrice
    }
}

[[cccc::test]]
void test_other_namespaces(void) {
    struct twice t = {.twice = 1}, *p = &t;
    Names        n = {.thrice = 2, .call = twice_int};
    AssertEq(t.twice, 1);
    AssertEq(p->twice, 1);
    AssertEq(twice p->twice, 2);
    AssertEq(n.thrice, 2);
    AssertEq(thrice n.thrice, 6);
    goto twice;
twice:
    AssertEq(n.call(2), 4);
}
