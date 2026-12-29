// @to_string and @from_string on structs.
#include <cccc/constructors.h>
#include <cccc/derive.h>
#include <cccc/methods.h>
#include <cccc/testing.h>
#include <complex.h>
#include <math.h>

typedef enum { RED, GREEN = 5 } Color;

@text
@dump
@destroy
@equals
typedef struct Rec {
    char  name[4];
    Color color;
    int   n;
    int  *v @owned(n);
    char *title @owned;
    char *@owned *tags @owned(m);
    unsigned char m;
    struct { int x, y; } p;
    int   grid[2][2];
    struct Rec *next @owned;
    int   port = 8080;
    int   hidden @skip("dump") = 9;
    double _Complex z;
    __int128 big;
    unsigned _BitInt(70) wide;
    bool on;
    unsigned bits : 3;
} Rec;

#define FAILS(T, text, position)                                               \
    do {                                                                       \
        T target, before;                                                      \
        memset(&target, 0x5a, sizeof target);                                  \
        memcpy(&before, &target, sizeof target);                               \
        AssertEq(T.from_string(text, &target), position);                      \
        AssertTrue(!memcmp(&before, &target, sizeof target));                  \
    } while (0)

@test void round_trip(void) {
    int   v[]    = {1, -2};
    char *tags[] = {"a", "b\"\n\x01, }"};
    Rec   next   = {.color = 3, .z = CMPLX(-1.5, -INFINITY), .hidden = 9},
        rec      = {"abcd", GREEN, 2, v, "h\\é", tags, 2, {3, 4}, {{1, 2}, {3, 4}},
                    &next, 7, 9, CMPLX(0.1, -2), -((__int128)1 << 100),
                    ((unsigned _BitInt(70))1 << 69), true, 5},
        copy;
    char   text[1024], dumped[1024] = {0};
    size_t length = rec.to_string(text, sizeof text);
    AssertEq(length, strlen(text));
    AssertEq(rec.to_string(0, 0), length);

    FILE *file = tmpfile();
    rec.dump(file);
    rewind(file);
    fread(dumped, 1, sizeof dumped - 1, file);
    fclose(file);
    AssertStrEq(text, dumped);

    AssertEq(Rec.from_string(text, &copy), 0);
    AssertTrue(copy == rec);
    copy.destroy();
}

@test void limits(void) {
    Rec  low = {.big = -((__int128)1 << 126) * 2}, high = {.big = ~low.big}, copy;
    char text[512];
    high.wide = ~high.wide;
    low.hidden = high.hidden = 9;
    low.to_string(text, sizeof text);
    AssertEq(Rec.from_string(text, &copy), 0);
    AssertTrue(copy == low);
    high.to_string(text, sizeof text);
    AssertEq(Rec.from_string(text, &copy), 0);
    AssertTrue(copy == high);
}

@text typedef struct { __int128 v; } Wide;
@text typedef struct { unsigned _BitInt(70) v; } Odd;
@text typedef struct { double v; } Real;
@text typedef struct { double _Complex v; } Complex;
@text typedef struct { char s[4]; int v; } Small;

@test void mistakes(void) {
    FAILS(Small, "", 1);
    FAILS(Small, "{ v = 1 }", 9);              // no s
    FAILS(Small, "{ w = 1 }", 3);              // no such member
    FAILS(Small, "{ v = 1, v = 1 }", 10);
    FAILS(Small, "{ s = \"abcde\" }", 12);
    FAILS(Small, "{ s = \"\\8\" }", 8);
    FAILS(Small, "{ s = \"\\777\" }", 8);
    FAILS(Small, "{ s = \"\\u0041\" }", 8);
    FAILS(Small, "{ s = \"a\", v = 1 } x", 20);
    FAILS(Small, "{ s = \"a\", v = 1.0 }", 16);
    FAILS(Wide, "{ v = 170141183460469231731687303715884105728 }", 7);
    FAILS(Wide, "{ v = -170141183460469231731687303715884105729 }", 7);
    FAILS(Odd, "{ v = 1180591620717411303424 }", 7);
    FAILS(Odd, "{ v = -1 }", 7);
    FAILS(Real, "{ v = 1e999 }", 7);
    FAILS(Complex, "{ v = 1 }", 8);
}

@test void looser_than_written(void) {
    Small small;
    AssertEq(Small.from_string("Other{v=3,s=\"\\101\\n\"}", &small), 0);
    AssertTrue(small.v == 3 && !strcmp(small.s, "A\n"));
    AssertEq(Small.from_string("struct Small {\n\ts = \"\",\n\tv = -0\n}\n", &small),
             0);
    AssertTrue(!small.v && !*small.s);
    Real real;
    AssertEq(Real.from_string("{ v = -inf }", &real), 0);
    AssertTrue(real.v < 0 && isinf(real.v));
    AssertEq(Real.from_string("{ v = nan }", &real), 0);
    AssertTrue(isnan(real.v));
}

@text typedef struct { int x; } Inner;
typedef struct { int y; } Own;
@method(to_string) size_t own_write(const Own *o, char *b, size_t n) {
    return (size_t)snprintf(b, n, "<%d>", o->y);
}
@static_method(Own, from_string) long own_read(const char *s, Own *o) {
    int y;
    if (sscanf(s, "<%d>", &y) != 1)
        return 2;
    o->y = y;
    return 0;
}
@text typedef struct { Inner in; Own own; int last; } Outer;

@test void own_functions(void) {
    Outer outer = {{1}, {2}, 3}, copy;
    char  text[128];
    outer.to_string(text, sizeof text);
    AssertStrEq(text, "Outer { in = Inner { x = 1 }, own = <2>, last = 3 }");
    AssertEq(Outer.from_string(text, &copy), 0);
    AssertTrue(copy.in.x == 1 && copy.own.y == 2 && copy.last == 3);
    FAILS(Outer, "{ in = { x = 1 }, own = <a>, last = 3 }", 26);
    FAILS(Outer, "{ in = { x = 1, y = 2 } }", 17);
}

@to_string typedef struct { int *address, *none; const char *text @content; } Written;

@test void addresses(void) {
    int     i;
    Written w = {&i, 0, "t"};
    char    text[128], wanted[128];
    w.to_string(text, sizeof text);
    snprintf(wanted, sizeof wanted,
             "Written { address = %p, none = NULL, text = \"t\" }", (void *)&i);
    AssertStrEq(text, wanted);
}

@text typedef struct { Color e : 2; } Narrow;

@test void enum_that_does_not_fit(void) {
    Narrow n;
    AssertEq(Narrow.from_string("{ e = RED }", &n), 0);
    FAILS(Narrow, "{ e = GREEN }", 7);
}
