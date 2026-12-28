// @dump.
#include <stdio.h>

#include <cccc/derive/dump.h>
#include <cccc/methods.h>
#include <cccc/testing.h>
#include <complex.h>
#include <limits.h>
#include <string.h>

static char text[2048];

#define DUMPED(value, expected)                                                \
    do {                                                                       \
        FILE *f = tmpfile();                                                   \
        (value).dump(f);                                                       \
        long size = ftell(f);                                                  \
        rewind(f);                                                             \
        text[fread(text, 1, size, f)] = 0;                                     \
        fclose(f);                                                             \
        AssertStrEq(text, expected);                                           \
    } while (0)

typedef enum { RED, GREEN = 5, CRIMSON = 0 } Color;
typedef enum { HUGE_VALUE = LLONG_MAX, LOW = -1 } Wide;

@dump
typedef struct {
    int           i;
    unsigned long u;
    char          c;
    _Bool         ok;
    Color         color, other;
    Wide          wide;
    int           bits : 3;
} Numbers;

@test void numbers(void) {
    Numbers n = {-1, ULONG_MAX, 'A', 1, GREEN, (Color)3, HUGE_VALUE, -2};
    DUMPED(n, "Numbers { i = -1, u = 18446744073709551615, c = 65, ok = true, "
              "color = GREEN, other = 3, wide = HUGE_VALUE, bits = -2 }");
}

@dump
typedef struct { float f; double d; double _Complex z; float _Complex y; } Reals;

@test void reals(void) {
    Reals r = {0.5f, -0.1, CMPLX(1, -2), CMPLXF(0, 1.5f)};
    DUMPED(r, "Reals { f = 0.5, d = -0.10000000000000001, z = 1-2i, "
              "y = 0+1.5i }");
}

@dump
typedef struct { __int128 a; unsigned __int128 b; _BitInt(70) c; _BitInt(20) d; } Big;

@test void big_integers(void) {
    Big b = {(__int128)1 << 126, -1, -7, 9};
    b.a = -b.a * 2;
    DUMPED(b, "Big { a = -170141183460469231731687303715884105728, "
              "b = 340282366920938463463374607431768211455, c = -7, d = 9 }");
    b = (Big){0};
    DUMPED(b, "Big { a = 0, b = 0, c = 0, d = 0 }");
}

@dump
typedef struct { char full[2]; char s[24]; signed char bytes[2]; const char *raw @content(n); int n; } Texts;

@test void strings(void) {
    Texts t = {"ab", "\"q\"\\\n\t\r\x01\x7f%d\xc3\xa9", {1, 0}, "a\0b", 3};
    DUMPED(t, "Texts { full = \"ab\", s = \"\\\"q\\\"\\\\\\n\\t\\r\\001\\177%d\xc3\xa9\", "
              "bytes = { 1, 0 }, raw = \"a\\000b\", n = 3 }");
}

struct Plain { int a; };
@dump
struct Marked { int b; };
typedef struct { int v; } Own;
@method
void dump(const Own *own, FILE *out) { fprintf(out, "<%d>", own->v); }

@dump
struct Nested {
    struct Plain  plain;
    struct Marked marked;
    Own           own;
    struct { int x; } unnamed;
    struct { int y; };
    int           grid[2][2];
    struct Plain  many[2];
};

@test void nested(void) {
    struct Nested n = {{1}, {2}, {3}, {4}, {5}, {{1, 2}, {3, 4}}, {{6}, {7}}};
    DUMPED(n, "Nested { plain = Plain { a = 1 }, marked = Marked { b = 2 }, "
              "own = <3>, unnamed = { x = 4 }, y = 5, "
              "grid = { { 1, 2 }, { 3, 4 } }, "
              "many = { Plain { a = 6 }, Plain { a = 7 } } }");
}

typedef struct Late Late;
@dump
typedef struct Node {
    const char  *name @content;
    int         *v @owned(n);
    int          n;
    struct Node *next @owned;
    Late        *late @owned;
    void        *address;
} Node;
@dump
struct Late { int w; };

@test void pointers(void) {
    int  v[] = {1, 2};
    Late late = {8};
    Node last = {0}, first = {"ann", v, 2, &last, &late, 0};
    DUMPED(first,
           "Node { name = \"ann\", v = { 1, 2 }, n = 2, next = Node { "
           "name = NULL, v = NULL, n = 0, next = NULL, late = NULL, "
           "address = NULL }, late = Late { w = 8 }, address = NULL }");
}

@dump
typedef struct {
    int shown;
    int hidden @dump_skip;
    union { int i; float f; } either @dump_skip;
} Skips;
@dump
struct Nothing {};

@test void left_out(void) {
    Skips          s = {1, 2};
    struct Nothing n;
    DUMPED(s, "Skips { shown = 1 }");
    DUMPED(n, "Nothing { }");
}
