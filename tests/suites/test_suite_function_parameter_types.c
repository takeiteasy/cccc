// Parameters declared as functions, named or not.
#include <cccc/testing.h>
#pragma cccc suite begin "function_parameter_types"

typedef int Word;
typedef struct {
    int a;
} Box;

static int twice(int x) {
    return x * 2;
}
static int plus(int x, Word y) {
    return x + y;
}
static Box boxed(Word x) {
    return (Box){x};
}

// A type name after "(" starts a parameter list, not a parenthesised name.
static int  unnamed(int(int), int(int, Word), Box(Word), int(void), int());
static int  nested(int(int(int)), int x);
static int  named(int f(int), int(g)(int, Word), Box (*h)(Word));
static Word hides(int(Word), int Word);

#define SAME(f, type) static_assert(_Generic(&f, type: 1, default: 0))
SAME(unnamed, int (*)(int (*)(int), int (*)(int, int), Box (*)(int),
                      int (*)(void), int (*)()));
SAME(nested, int (*)(int (*)(int (*)(int)), int));
SAME(named, int (*)(int (*)(int), int (*)(int, int), Box (*)(int)));
SAME(hides, int (*)(int (*)(int), int));
static_assert(_Generic((Box(*)(Box(Word)))0, Box (*)(Box (*)(int)): 1,
                       default: 0));

static int seven(void) {
    return 7;
}
static int apply_twice(int f(int)) {
    return f(f(1));
}
static int unnamed(int a(int), int b(int, Word), Box c(Word), int d(void),
                   int e()) {
    return a(1) + b(2, 3) + c(4).a + d() + e();
}
static int nested(int f(int(int)), int x) {
    return f(twice) + x;
}
static int named(int f(int), int(g)(int, Word), Box (*h)(Word)) {
    return f(1) + g(2, 3) + h(4).a;
}
static Word hides(int f(Word), int Word) {
    return f(Word);
}

[[cccc::test]]
void calls(void) {
    AssertEq(unnamed(twice, plus, boxed, seven, seven), 25);
    AssertEq(nested(apply_twice, 3), 7);
    AssertEq(named(twice, plus, boxed), 11);
    AssertEq(hides(twice, 4), 8);
}
#pragma cccc suite end
