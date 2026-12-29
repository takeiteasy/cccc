// @json: writing, reading, and the marks on members.
#include <cccc/constructors.h>
#include <cccc/derive.h>
#include <cccc/methods.h>
#include <cccc/testing.h>
#include <float.h>
#include <limits.h>
#include <math.h>

typedef enum { DRAFT, FINAL, OLD = -4 } State;

@json
@destroy
@equals
typedef struct {
    char  *title @owned;
    State  state;
    int    n;
    int   *words @owned(n);
    int    port = (8000 + 80);
    int    id @json_name("doc \"id\"\n");
    int    cache @skip("json") = 9;
} Doc;

// Text and its position: every failure leaves the target alone.
#define FAILS(T, text, position)                                               \
    do {                                                                       \
        T target, before;                                                      \
        memset(&target, 0x5a, sizeof target);                                  \
        memcpy(&before, &target, sizeof target);                               \
        AssertEq(T.from_json(text, &target), position);                        \
        AssertTrue(!memcmp(&before, &target, sizeof target));                  \
    } while (0)

@test void round_trip(void) {
    int    words[] = {3, -4};
    Doc    doc     = {"a\x01\n\"\\/é", FINAL, 2, words, 1, 7, 9}, copy;
    char   text[256];
    size_t length = doc.to_json(text, sizeof text);
    AssertStrEq(text, "{\"title\":\"a\\u0001\\n\\\"\\\\/é\",\"state\":\"FINAL\","
                      "\"n\":2,\"words\":[3,-4],\"port\":1,"
                      "\"doc \\\"id\\\"\\u000a\":7}");
    AssertEq(length, strlen(text));
    AssertEq(doc.to_json(0, 0), length);
    AssertEq(Doc.from_json(text, &copy), 0);
    AssertTrue(copy == doc && copy.title != doc.title);
    copy.destroy();

    char part[8];
    AssertEq(doc.to_json(part, sizeof part), length);
    AssertStrEq(part, "{\"title");
    AssertEq(doc.to_json(part, 1), length);
    AssertStrEq(part, "");
}

@test void members_may_vary(void) {
    Doc doc;
    AssertEq(Doc.from_json(" { \"words\" : [ 1 , 2 , 3 ] ,\n\t\"new\":{\"a\":[1,"
                           "{},[],\"}\",null,true,-1.5e+3]},\"state\":-4,"
                           "\"doc \\u0022id\\\"\\n\":-0,\"title\":null } ",
                           &doc),
             0);
    AssertTrue(!doc.title && doc.state == OLD && doc.n == 3 && doc.words[2] == 3);
    AssertTrue(doc.port == 8080 && doc.id == 0 && doc.cache == 9);
    doc.destroy();
    // A null array leaves its length as it is.
    AssertEq(Doc.from_json("{\"title\":\"\",\"state\":7,\"words\":null,\"n\":5,"
                           "\"doc \\\"id\\\"\\n\":1}",
                           &doc),
             0);
    AssertTrue(!doc.words && doc.n == 5 && !*doc.title && doc.state == 7);
    doc.destroy();
    AssertEq(Doc.from_json("{\"title\":\"\",\"state\":7,\"words\":[],\"n\":-2,"
                           "\"doc \\\"id\\\"\\n\":1}",
                           &doc),
             0);
    AssertTrue(doc.words && doc.n == -2);
    doc.destroy();
}

@test void mistakes(void) {
    FAILS(Doc, "", 1);
    FAILS(Doc, "[]", 1);
    FAILS(Doc, "{}", 2);                                   // no title
    FAILS(Doc, "{\"title\":\"a\",\"title\":\"b\"}", 14);   // twice
    FAILS(Doc, "{\"title\":\"a\" \"n\":1}", 14);
    FAILS(Doc, "{\"title\":\"a\",}", 14);
    FAILS(Doc, "{,}", 2);
    FAILS(Doc, "{\"title\":\"a\nb\"}", 12);
    FAILS(Doc, "{\"title\":\"a\\x\"}", 12);
    FAILS(Doc, "{\"title\":\"\\u0000\"}", 11);
    FAILS(Doc, "{\"title\":\"\\ud800\"}", 11);
    FAILS(Doc, "{\"title\":\"\\udc00\"}", 11);
    FAILS(Doc, "{\"title\":5}", 10);
    FAILS(Doc, "{\"state\":\"FINA\"}", 10);
    FAILS(Doc, "{\"state\":FINAL}", 10);
    FAILS(Doc, "{\"title\":null,\"state\":1,\"n\":3,\"words\":[1,2]}", 29);
    FAILS(Doc, "{\"n\":1.0}", 6);
    FAILS(Doc, "{\"title\":null,\"state\":1,\"n\":2147483648,\"words\":null}",
          29);
    FAILS(Doc, "{\"port\":2147483648}", 9);
    FAILS(Doc, "{\"port\":+1}", 9);
    FAILS(Doc, "{\"port\":01}", 9);
    FAILS(Doc, "{\"words\":[1,]}", 13);
    FAILS(Doc, "{\"words\":[1", 12);
    FAILS(Doc, "{\"x\":tru}", 6);
}

@json
@equals
typedef struct {
    signed char        sc;
    unsigned char      uc;
    short              s;
    long long          ll;
    unsigned long long ull;
    int                bits : 3;
    unsigned           ubits : 63 - 60;
    bool               on;
    float              f;
    double             d;
    long double        ld;
} Numbers;

@test void numbers(void) {
    Numbers low  = {SCHAR_MIN, 0, SHRT_MIN, LLONG_MIN, 0, -4, 0, false,
                    -FLT_TRUE_MIN, DBL_TRUE_MIN, -1},
            high = {SCHAR_MAX, UCHAR_MAX, SHRT_MAX, LLONG_MAX, ULLONG_MAX, 3, 7,
                    true, FLT_MAX, DBL_MAX, 0.1L},
            back;
    char text[512];
    low.to_json(text, sizeof text);
    AssertEq(Numbers.from_json(text, &back), 0);
    AssertTrue(back == low);
    high.to_json(text, sizeof text);
    AssertEq(Numbers.from_json(text, &back), 0);
    AssertTrue(back == high);
}

@json typedef struct { signed char v; } Tiny;
@json typedef struct { unsigned v : 3; } Bits;
@json typedef struct { unsigned long long v; } Huge;
@json typedef struct { long long v; } Long;
@json typedef struct { bool v; } Bool;
@json typedef struct { float v; } Real;
@json typedef struct { double v; } Double;

@test void numbers_that_do_not_fit(void) {
    FAILS(Tiny, "{\"v\":128}", 6);
    FAILS(Tiny, "{\"v\":-129}", 6);
    FAILS(Bits, "{\"v\":8}", 6);
    FAILS(Bits, "{\"v\":-1}", 6);
    FAILS(Huge, "{\"v\":18446744073709551616}", 6);
    FAILS(Huge, "{\"v\":-1}", 6);
    FAILS(Long, "{\"v\":9223372036854775808}", 6);
    FAILS(Long, "{\"v\":-9223372036854775809}", 6);
    FAILS(Bool, "{\"v\":1}", 6);
    FAILS(Real, "{\"v\":1e39}", 6);
    FAILS(Double, "{\"v\":1e999}", 6);
    FAILS(Double, "{\"v\":.5}", 6);
    FAILS(Double, "{\"v\":1.}", 6);
    FAILS(Double, "{\"v\":nan}", 6);
}

@test void shortest_digits(void) {
    char   text[64];
    Double d = {0.1};
    d.to_json(text, sizeof text);
    AssertStrEq(text, "{\"v\":0.1}");
    Real f = {0.1f};
    f.to_json(text, sizeof text);
    AssertStrEq(text, "{\"v\":0.1}");
    d.v = -1 / 0.0;
    d.to_json(text, sizeof text);
    AssertStrEq(text, "{\"v\":null}");
    AssertEq(Double.from_json(text, &d), 0);
    AssertTrue(isnan(d.v));
}

@json
@destroy
@equals
typedef struct Tree {
    char         name[4];
    int          grid[2][2];
    struct { int x; struct { int y; } in; };
    char        *raw @owned(size);
    int          size @skip("json");
    char *@owned *tags @owned(count);
    unsigned char count;
    struct Tree *left @owned;
    struct Tree *right @owned;
} Tree;

@test void nested(void) {
    char *tags[] = {"x", 0};
    Tree  leaf   = {.name = "abcd"},
         tree    = {"ab", {{1, 2}, {3, 4}}, {5, {6}}, "a\0b", 3, tags, 2, &leaf},
         copy;
    char text[512];
    tree.to_json(text, sizeof text);
    AssertStrEq(
        text,
        "{\"name\":\"ab\",\"grid\":[[1,2],[3,4]],\"x\":5,\"in\":{\"y\":6},"
        "\"raw\":\"a\\u0000b\",\"tags\":[\"x\",null],\"count\":2,\"left\":"
        "{\"name\":\"abcd\",\"grid\":[[0,0],[0,0]],\"x\":0,\"in\":{\"y\":0},"
        "\"raw\":null,\"tags\":null,\"count\":0,\"left\":null,\"right\":null},"
        "\"right\":null}");
    AssertEq(Tree.from_json(text, &copy), 0);
    AssertTrue(copy == tree && copy.size == 3 && !copy.raw[3]);
    copy.destroy();

    // Too long for `name`, an array short and long, more tags than `count` holds.
    FAILS(Tree, "{\"name\":\"abcde\"}", 14);
    FAILS(Tree, "{\"grid\":[[1,2],[3]]}", 18);
    FAILS(Tree, "{\"grid\":[[1,2,3]]}", 15);
    char *many = malloc(4096), *to = many;
    to += sprintf(to, "{\"tags\":[");
    for (int i = 0; i < 256; i++)
        to += sprintf(to, "\"t\",");
    strcpy(to - 1, "]}");
    Tree none;
    AssertTrue(Tree.from_json(many, &none) > 1000);
    free(many);
}

@json @destroy typedef struct Link { struct Link *next @owned; } Link;

@test void depth(void) {
    char *text = calloc(1, 20000);
    for (int extra = 0; extra < 2; extra++) {
        *text = 0;
        char *to = text;
        for (int i = 0; i < 999 + extra; i++)
            to += sprintf(to, "{\"next\":");
        to += sprintf(to, "{\"next\":null}");
        memset(to, '}', 999 + extra);
        to[999 + extra] = 0;
        Link link;
        AssertEq(Link.from_json(text, &link), extra ? 8001 : 0);
        if (!extra)
            link.destroy();
    }
    // Values that are skipped count too.
    memcpy(text, "{\"a\":", 5);
    memset(text + 5, '[', 5000);
    Link link;
    AssertEq(Link.from_json(text, &link), 1005);
    free(text);
}

// Owns a struct that is defined, and marked, later.
typedef struct Later Later;
@json @destroy typedef struct { Later *later @owned; } Early;
@json @destroy struct Later { char *s @owned; int v = 3; };

@test void defined_later(void) {
    Later later = {"x", 1};
    Early early = {&later}, copy;
    char  text[64];
    early.to_json(text, sizeof text);
    AssertStrEq(text, "{\"later\":{\"s\":\"x\",\"v\":1}}");
    AssertEq(Early.from_json("{\"later\":{\"s\":\"x\"}}", &copy), 0);
    AssertTrue(copy.later->v == 3 && !strcmp(copy.later->s, "x"));
    copy.destroy();
    FAILS(Early, "{\"later\":{\"s\":\"x\",\"v\":\"\"}}", 23);
}

typedef struct { int y, m; } Date;
@method(to_json) size_t date_write(const Date *d, char *b, size_t n) {
    return (size_t)snprintf(b, n, "\"%d-%d\"", d->y, d->m);
}
@static_method(Date, from_json) long date_read(const char *s, Date *d) {
    Date t;
    if (!strcmp(s, "\"no memory\""))
        return -1;
    if (sscanf(s, "\"%d-%d\"", &t.y, &t.m) != 2)
        return 3;
    *d = t;
    return 0;
}
@json typedef struct { int a; Date date; } Dated;

@test void own_functions(void) {
    Dated dated = {1, {2026, 12}}, copy;
    char  text[64];
    dated.to_json(text, sizeof text);
    AssertStrEq(text, "{\"a\":1,\"date\":\"2026-12\"}");
    AssertEq(Dated.from_json(text, &copy), 0);
    AssertTrue(copy.date.y == 2026 && copy.date.m == 12);
    FAILS(Dated, "{\"date\": \"x,}\" }", 12);
    FAILS(Dated, "{\"date\":\"no memory\"}", -1);
}

@to_json
typedef struct {
    const int     a;
    char         *text @content;
    const double *v @content(n);
    int           n;
    int          *skipped @skip("json");
} Written;

@test void content(void) {
    double  v[] = {0.5, 2};
    Written w   = {1, "x", v, 2};
    char    text[64];
    w.to_json(text, sizeof text);
    AssertStrEq(text, "{\"a\":1,\"text\":\"x\",\"v\":[0.5,2],\"n\":2}");
}

@json typedef struct { const int a; const char s[4]; } Constant;

@test void constant_members(void) {
    Constant c;
    AssertEq(Constant.from_json("{\"s\":\"abcd\",\"a\":3}", &c), 0);
    AssertTrue(c.a == 3 && !memcmp(c.s, "abcd", 4));
}

@json typedef struct { State e : 2; } Narrow;

@test void enum_that_does_not_fit(void) {
    Narrow n;
    AssertEq(Narrow.from_json("{\"e\":\"FINAL\"}", &n), 0);
    AssertEq(n.e, FINAL);
    FAILS(Narrow, "{\"e\":\"OLD\"}", 6);
    FAILS(Narrow, "{\"e\":-4}", 6);
}

// @destroy first, and lengths that are const, a bit-field and small.
@destroy
@json
@text
typedef struct {
    const int   n;
    int        *v @owned(n);
    int         bits : 3;
    char       *p @owned(bits);
    signed char m;
    short      *w @owned(m);
} Lengths;

@test void lengths(void) {
    Lengths x;
    AssertEq(Lengths.from_json("{\"v\":[1,2],\"p\":\"abc\",\"w\":[],\"n\":2}", &x),
             0);
    AssertTrue(x.n == 2 && x.bits == 3 && x.m == 0 && x.v[1] == 2);
    x.destroy();
    FAILS(Lengths, "{\"v\":[1,2],\"p\":\"abc\",\"w\":[],\"n\":3}", 33);
    FAILS(Lengths, "{\"p\":\"abcd\"}", 12);
    AssertEq(Lengths.from_string("{ v = { 1 }, p = \"\", w = { 1, 2 } }", &x), 0);
    AssertTrue(x.n == 1 && x.m == 2 && x.w[1] == 2);
    x.destroy();
}

@json @text typedef struct {} Empty;
@json @text typedef struct { union { int a @skip("json", "dump"); }; } Hidden;

@test void nothing_to_write(void) {
    Empty  e;
    Hidden h = {1};
    char   text[32];
    e.to_json(text, sizeof text);
    AssertStrEq(text, "{}");
    AssertEq(Empty.from_json(" { } ", &e), 0);
    e.to_string(text, sizeof text);
    AssertEq(Empty.from_string(text, &e), 0);
    h.to_json(text, sizeof text);
    AssertStrEq(text, "{}");
    AssertEq(Hidden.from_json(text, &h), 0);
    AssertEq(h.a, 0);
    h.to_string(text, sizeof text);
    AssertEq(Hidden.from_string(text, &h), 0);
}
