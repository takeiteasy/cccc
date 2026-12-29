// @binary: the bytes, reading them back, and damaged data.
#include <cccc/constructors.h>
#include <cccc/derive.h>
#include <cccc/methods.h>
#include <cccc/testing.h>
#include <complex.h>
#include <float.h>
#include <limits.h>
#include <math.h>

#pragma cccc comptime begin
// The hash that starts the bytes of struct `name`.
@comptime Node *shape_of(Node *name) {
    Obj  *fn   = TypeMethod(GetType(StringLiteralValue(name)), "__cccc_serialize");
    char *hash = strrchr(ObjName(fn), '_') + 1;
    return Quote(__cccc_format("0x%sull", hash));
}

@comptime Node *PUT(Node *type, Node *value, Node *buf, Node *size) {
    return Serialize(GetType(StringLiteralValue(type)), value, buf, size);
}

@comptime Node *GET(Node *type, Node *buf, Node *size, Node *out) {
    return Deserialize(GetType(StringLiteralValue(type)), buf, size, out);
}
#pragma cccc comptime end

typedef enum { RED, GREEN = 5 } Color;
typedef struct { short x; signed char y; } Point;

@binary
@destroy
@equals
typedef struct Rec {
    unsigned char  u8;
    int            i32;
    long long      i64;
    bool           on;
    Color          color;
    int            bits : 3;
    unsigned _BitInt(13) b13;
    _BitInt(70)    b70;
    float          f;
    double         d;
    float _Complex z;
    char           name[4];
    unsigned char  raw[3];
    Point          p;
    struct { char in; };
    char          *text @owned;
    char          *none @owned;
    char          *bytes @owned(n);
    int            n;
    short         *one @owned;
    char          *@owned *words @owned(m);
    unsigned char  m;
    int            cache @skip = 7;
} Rec;

static const unsigned char rec_bytes[] = {
    200,                                                 // u8
    0xfe, 0xff, 0xff, 0xff,                              // i32
    8, 7, 6, 5, 4, 3, 2, 1,                              // i64
    1,                                                   // on
    5, 0, 0, 0,                                          // color
    0xfd, 0xff, 0xff, 0xff,                              // bits
    0xff, 0x1f,                                          // b13
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, // b70
    0, 0, 0x80, 0x3f,                                    // f
    0, 0, 0, 0, 0, 0, 0, 0x80,                           // d
    0, 0, 0, 0x40, 0, 0, 0x80, 0xbf,                     // z
    2, 0, 0, 0, 0, 0, 0, 0, 'a', 'b',                    // name
    1, 0, 3,                                             // raw
    0xff, 0xff, 2,                                       // p
    0xfe,                                                // in
    1, 1, 0, 0, 0, 0, 0, 0, 0, 't',                      // text
    0,                                                   // none
    1, 3, 0, 0, 0, 0, 0, 0, 0, 'x', 0, 'y',              // bytes
    3, 0, 0, 0,                                          // n
    1, 9, 0,                                             // one
    1, 2, 0, 0, 0, 0, 0, 0, 0,                           // words
    1, 1, 0, 0, 0, 0, 0, 0, 0, 'w', 0,
    2,                                                   // m
};

static void fill(Rec *rec) {
    static short one     = 9;
    static char *words[] = {"w", 0};
    *rec = (Rec){.u8 = 200, .i32 = -2, .i64 = 0x0102030405060708, .on = true,
                 .color = GREEN, .bits = -3, .b13 = 8191, .b70 = -1, .f = 1,
                 .d = -0.0, .z = CMPLXF(2, -1), .name = "ab", .raw = {1, 0, 3},
                 .p = {-1, 2}, .in = -2, .text = "t", .bytes = "x\0y", .n = 3,
                 .one = &one, .words = words, .m = 2, .cache = 1};
}

@test void exact_bytes(void) {
    Rec           rec, copy;
    unsigned char out[256];
    size_t        size = 8 + sizeof rec_bytes;
    fill(&rec);
    AssertEq(rec.serialize(0, 0), size);
    AssertEq(rec.serialize(out, sizeof out), size);
    unsigned long long shape = 0;
    for (int i = 0; i < 8; i++)
        shape |= (unsigned long long)out[i] << 8 * i;
    AssertTrue(shape == shape_of("Rec"));
    // The format, and with it the hash, is the same everywhere.
    AssertTrue(shape == 0xae489d061fb7b025ull);
    AssertTrue(!memcmp(out + 8, rec_bytes, sizeof rec_bytes));
    AssertEq(Rec.deserialize(out, size, &copy), 0);
    AssertTrue(copy == rec && copy.cache == 7 && signbit(copy.d));
    AssertTrue(copy.text != rec.text && copy.words[0] != rec.words[0]);
    copy.destroy();
}

@test void short_buffers(void) {
    Rec           rec;
    unsigned char out[256];
    size_t        size = 8 + sizeof rec_bytes;
    fill(&rec);
    for (size_t room = 0; room < size; room++) {
        memset(out, 0xa5, sizeof out);
        AssertEq(rec.serialize(out, room), size);
        for (size_t i = room; i < size; i++)
            AssertEq(out[i], 0xa5);
    }
}

// Every cut and every changed byte fails cleanly, or is read.
@test void damage(void) {
    Rec           rec, target, before;
    unsigned char good[256];
    fill(&rec);
    long size = (long)rec.serialize(good, sizeof good);
    memset(&before, 0x5a, sizeof before);
    for (long cut = 0; cut < size; cut++) {
        unsigned char *part = malloc(cut ? (size_t)cut : 1);
        memcpy(part, good, (size_t)cut);
        memcpy(&target, &before, sizeof target);
        long at = Rec.deserialize(part, (size_t)cut, &target);
        AssertTrue(at >= 1 && at <= cut + 1);
        AssertTrue(!memcmp(&target, &before, sizeof target));
        free(part);
    }
    AssertEq(Rec.deserialize(good, (size_t)size + 1, &target), size + 1);
    AssertEq(Rec.deserialize(0, 0, &target), 1);
    static const unsigned char values[] = {0, 1, 2, 0x7f, 0x80, 0xff};
    for (long i = 0; i < size; i++)
        for (int k = 0; k < 6; k++) {
            unsigned char was = good[i];
            good[i]           = values[k];
            memcpy(&target, &before, sizeof target);
            long at = Rec.deserialize(good, (size_t)size, &target);
            AssertTrue(at >= 0 && at <= size + 1);
            if (i < 8 && was != good[i])
                AssertEq(at, 1);
            if (at)
                AssertTrue(!memcmp(&target, &before, sizeof target));
            else
                target.destroy();
            good[i] = was;
        }
}

// Where the mistake is, counted from 1 after the hash.
@test void mistakes(void) {
    static const struct { int at, value, position; } wrong[] = {
        {13, 2, 14},    // on: neither 0 nor 1
        {18, 4, 19},    // bits: 4 is more than 3 bits hold
        {23, 0xff, 23}, // b13
        {32, 0x7f, 25}, // b70: not sign-extended
        {53, 5, 54},    // name: longer than its array
        {62, 0, 63},    // name: a zero in it
        {70, 2, 71},    // text: neither 0 nor 1
        {78, 1, 72},    // text: longer than the data
        {93, 4, 94},    // n: not the length of bytes
        {120, 3, 121},  // m: not the length of words
    };
    Rec           rec, copy;
    unsigned char out[256];
    fill(&rec);
    size_t size = rec.serialize(out, sizeof out);
    for (size_t i = 0; i < sizeof wrong / sizeof *wrong; i++) {
        unsigned char *byte = out + 8 + wrong[i].at, was = *byte;
        *byte               = (unsigned char)wrong[i].value;
        AssertEq(Rec.deserialize(out, size, &copy), 8 + wrong[i].position);
        *byte = was;
    }
}

// The link can be anywhere in the struct.
#define LIST(T, FIRST, MIDDLE, LAST)                                           \
    @binary @destroy typedef struct T {                                        \
        FIRST int a; MIDDLE char *b @owned; LAST                               \
    } T;                                                                       \
    static int check_##T(int count, size_t bytes) {                            \
        T *head = 0, copy;                                                     \
        for (int i = count; i > 0; i--) {                                      \
            T *node = calloc(1, sizeof *node);                                 \
            node->a = i; node->next = head; head = node;                       \
        }                                                                      \
        size_t size = head->serialize(0, 0);                                   \
        void  *out  = malloc(size);                                            \
        head->serialize(out, size);                                            \
        if (size != bytes || T.deserialize(out, size, &copy))                  \
            return 1;                                                          \
        int  seen = 0;                                                         \
        for (const T *p = &copy; p; p = p->next)                               \
            if (p->a != ++seen || p->b)                                        \
                return 2;                                                      \
        copy.destroy(); head->destroy(); free(head); free(out);                \
        return seen != count;                                                  \
    }
LIST(NextFirst, struct NextFirst *next @owned;, , )
LIST(NextMiddle, , struct NextMiddle *next @owned;, )
LIST(NextLast, , , struct NextLast *next @owned;)

@test void chains(void) {
    for (int count = 1; count < 4; count++) {
        size_t bytes = 8 + 6 * (size_t)count;
        AssertEq(check_NextFirst(count, bytes), 0);
        AssertEq(check_NextMiddle(count, bytes), 0);
        AssertEq(check_NextLast(count, bytes), 0);
    }
    AssertEq(check_NextFirst(100000, 600008), 0);
    AssertEq(check_NextLast(100000, 600008), 0);
}

@binary
@lifecycle
@equals
typedef struct Tree {
    struct Tree *left @owned;
    int          v;
    struct Tree *right @owned;
    struct Tree *kids @owned(count);
    int          count;
} Tree;

static Tree *grow(int depth, int *v) {
    if (!depth)
        return 0;
    Tree *t  = calloc(1, sizeof *t);
    t->left  = grow(depth - 1, v);
    t->v     = (*v)++;
    t->right = grow(depth - 1 - *v % 2 * (depth > 1), v);
    if (*v % 3 == 0) {
        t->count = 2;
        t->kids  = calloc(2, sizeof *t);
        t->kids[1].v = (*v)++;
        t->kids[1].left = grow(1, v);
    }
    return t;
}

@test void trees(void) {
    int    v    = 0;
    Tree  *tree = grow(6, &v), copy;
    size_t size = tree->serialize(0, 0);
    void  *out  = malloc(size);
    tree->serialize(out, size);
    AssertEq(Tree.deserialize(out, size, &copy), 0);
    AssertTrue(copy == *tree && v > 20);
    copy.destroy();
    tree->destroy();
    free(tree);
    free(out);
}

// Every second node of a zigzag is a level.
@test void depth(void) {
    Tree nodes[2200] = {0}, copy;
    for (int i = 0; i < 2199; i++)
        if (i % 2)
            nodes[i].left = &nodes[i + 1];
        else
            nodes[i].right = &nodes[i + 1];
    size_t size = nodes->serialize(0, 0);
    void  *out  = malloc(size);
    nodes->serialize(out, size);
    AssertTrue(Tree.deserialize(out, size, &copy) > 0);
    size = nodes[400].serialize(out, size);
    AssertEq(Tree.deserialize(out, size, &copy), 0);
    copy.destroy();
    free(out);
}

@binary
@equals
typedef struct {
    signed char   c[2];
    short         s[2];
    unsigned      u[2];
    long          l[2];
    unsigned long long ull;
    __int128      wide[2];
    unsigned __int128 uwide;
    _BitInt(7)    b7[2];
    unsigned _BitInt(64) b64;
    _BitInt(65)   b65[2];
    unsigned _BitInt(100) b100;
    _Float16      half;
    float         f[2];
    double        d[2];
    double _Complex z[2];
    bool          on[3];
    int           grid[2][3];
    char          names[2][3];
    unsigned long long field : 40;
    bool          flag : 1;
    Color         color : 4;
} Limits;

@test void limits(void) {
    Limits a = {.c = {SCHAR_MIN, SCHAR_MAX}, .s = {SHRT_MIN, SHRT_MAX},
                .u = {0, UINT_MAX}, .l = {LONG_MIN, LONG_MAX}, .ull = ULLONG_MAX,
                .uwide = ~(unsigned __int128)0, .b7 = {-64, 63}, .b64 = ULLONG_MAX,
                .b100 = ~(unsigned _BitInt(100))0, .half = -65504,
                .f = {FLT_MIN, -FLT_MAX}, .d = {DBL_TRUE_MIN, DBL_MAX},
                .z = {CMPLX(1, -INFINITY), CMPLX(-0.0, 3)}, .on = {1, 0, 1},
                .grid = {{1, 2, 3}, {-4, -5, -6}}, .names = {"abc", "d"},
                .field = (1ull << 40) - 1, .flag = true, .color = GREEN}, b;
    a.wide[0] = (__int128)1 << 126;
    a.wide[1] = -a.wide[0] - a.wide[0];
    a.b65[0]  = (_BitInt(65))ULLONG_MAX;
    a.b65[1]  = -a.b65[0] - 1;
    unsigned char out[400];
    size_t        size = a.serialize(out, sizeof out);
    AssertEq(Limits.deserialize(out, size, &b), 0);
    AssertTrue(a == b);
}

@binary typedef struct { double d; float f; } Real;

@test void nan_bits(void) {
    unsigned long long d = 0x7ff8000000001234;
    unsigned           f = 0xffc00abc;
    Real               a, b;
    memcpy(&a.d, &d, 8);
    memcpy(&a.f, &f, 4);
    unsigned char out[20];
    AssertEq(a.serialize(out, sizeof out), 20);
    AssertEq(Real.deserialize(out, 20, &b), 0);
    AssertTrue(!memcmp(&a.d, &b.d, 8) && !memcmp(&a.f, &b.f, 4));
}

@binary
@destroy
typedef struct {
    int   size @skip("serialize");
    int   n;
    int  *a @owned(n);
    char *b @owned(size);
    const int fixed;
    const int *const c @owned;
} Lengths;

@test void lengths(void) {
    int           v[] = {4, 5}, c = 6;
    unsigned char out[128];
    Lengths       a = {3, 2, v, "\0\0z", 8, &c}, b;
    AssertEq(Lengths.deserialize(out, a.serialize(out, sizeof out), &b), 0);
    AssertTrue(b.n == 2 && b.a[1] == 5 && b.size == 3 && b.b[2] == 'z');
    AssertTrue(b.fixed == 8 && *b.c == 6);
    b.destroy();
    // A negative length is no elements. NULL leaves the length as it is.
    Lengths e = {-1, -3, v, 0, 0, 0};
    AssertEq(Lengths.deserialize(out, e.serialize(out, sizeof out), &b), 0);
    AssertTrue(b.n == -3 && b.a && !b.b && !b.size);
    b.destroy();
    Lengths none = {.n = 9};
    AssertEq(Lengths.deserialize(out, none.serialize(out, sizeof out), &b), 0);
    AssertTrue(b.n == 9 && !b.a);
    b.destroy();
}

// Counts that claim more than there is.
@test void huge_counts(void) {
    int           v[] = {4, 5};
    unsigned char out[128];
    Lengths       a = {0, 2, v}, b;
    size_t        size = a.serialize(out, sizeof out);
    AssertEq(out[8 + 5], 2);
    static const unsigned char tops[] = {1, 0x20, 0x40, 0x7f, 0x80, 0xff};
    for (int k = 0; k < 6; k++) {
        out[8 + 12] = tops[k];
        AssertEq(Lengths.deserialize(out, size, &b), 14);
    }
}

typedef struct Later Later;

@binary
@destroy
typedef struct {
    int    id;
    Later *later @owned;
} Early;

@binary
@destroy
struct Later {
    char  *name @owned;
    Early *back @owned;
};

@test void defined_later(void) {
    unsigned char out[128];
    Early         leaf = {2, 0};
    Later         l    = {"later", &leaf};
    Early         a    = {1, &l}, b;
    size_t        size = a.serialize(out, sizeof out);
    AssertEq(size, 8 + 5 + l.serialize(0, 0));
    AssertEq(Early.deserialize(out, size, &b), 0);
    AssertTrue(b.id == 1 && b.later->back->id == 2 && !b.later->back->later);
    AssertStrEq(b.later->name, "later");
    b.destroy();
    out[8 + 5]++;
    AssertEq(Early.deserialize(out, size, &b), 14);
}

// One's own functions, with their size in front.
typedef struct { int v; } Own;

@method(serialize)
size_t own_write(const Own *o, void *b, size_t n) {
    if (n >= 1)
        *(char *)b = (char)('0' + o->v);
    return 1;
}

@static_method(Own, deserialize)
long own_read(const void *b, size_t n, Own *o) {
    if (n != 1 || *(const char *)b < '0')
        return *(const char *)b == '!' ? -1 : 1;
    o->v = *(const char *)b - '0';
    return 0;
}

@binary typedef struct { Own a[2]; int z; } Owns;

@test void own_functions(void) {
    Owns          a = {{{3}, {4}}, 5}, b;
    unsigned char out[64];
    size_t        size = a.serialize(out, sizeof out);
    AssertEq(size, 8 + 9 + 9 + 4);
    AssertTrue(out[8] == 1 && out[16] == '3');
    AssertEq(Owns.deserialize(out, size, &b), 0);
    AssertTrue(b.a[1].v == 4 && b.z == 5);
    out[25] = ' ';
    AssertEq(Owns.deserialize(out, size, &b), 26);
    out[25] = '!';
    AssertEq(Owns.deserialize(out, size, &b), -1);
}

// One generated function and one of one's own.
@serialize typedef struct { int v; } Writes;

@static_method(Writes, deserialize)
long writes_read(const void *b, size_t n, Writes *w) {
    if (n != 12)
        return 1;
    memcpy(&w->v, (const char *)b + 8, 4);
    return 0;
}

@deserialize typedef struct { int v; } Reads;

@method(serialize)
size_t reads_write(const Reads *r, void *b, size_t n) {
    Writes w = {r->v};
    return w.serialize(b, n);
}

@binary typedef struct { Writes w; Reads r; } Halves;

@test void half_generated(void) {
    Halves        a = {{3}, {4}}, b;
    unsigned char out[64];
    size_t        size = a.serialize(out, sizeof out);
    AssertEq(size, 8 + 20 + 20);
    AssertEq(Halves.deserialize(out, size, &b), 0);
    AssertTrue(b.w.v == 3 && b.r.v == 4);
}

@serialize
typedef struct {
    const char *s @content;
    int         n;
    const int  *v @content(n);
} View;

@test void content(void) {
    int  v[] = {1, 2};
    View a   = {"ab", 2, v};
    AssertEq(a.serialize(0, 0), 8 + 11 + 4 + 17);
}

// The hash follows what is stored.
@binary typedef struct { int a; short b; } Base;
@binary typedef struct { int a; short b; int c @skip; } Skipped;
@binary typedef struct { int A; short b; } Renamed;
@binary typedef struct { int a; int b; } Retyped;
@binary typedef struct { short b; int a; } Reordered;
@binary typedef struct { int a; short b; int c; } Added;
@binary typedef struct { int a; unsigned short b; } Resigned;
typedef struct { int a; short b; } Inner;
@binary typedef struct { Inner in; } HasInner;
@binary typedef struct { Base in; } HasMarked;
@binary typedef struct { Renamed in; } HasRenamed;
@binary typedef struct { char v[4]; } Text4;
@binary typedef struct { char v[5]; } Text5;
@binary typedef struct { signed char v[4]; } Bytes4;
@binary typedef struct { long v; } Long;
@binary typedef struct { long long v; } LongLong;
typedef enum { ONE } E1;
typedef enum { TWO, MINUS = -1 } E2;
@binary typedef struct { E1 e; } HasE1;
@binary typedef struct { E2 e; } HasE2;

@test void shapes(void) {
    unsigned long long base = shape_of("Base");
    AssertTrue(base == shape_of("Skipped"));
    AssertTrue(base != shape_of("Renamed") && base != shape_of("Retyped"));
    AssertTrue(base != shape_of("Reordered") && base != shape_of("Added"));
    AssertTrue(base != shape_of("Resigned"));
    AssertTrue(shape_of("HasInner") == shape_of("HasMarked"));
    AssertTrue(shape_of("HasInner") != shape_of("HasRenamed"));
    AssertTrue(shape_of("Text4") != shape_of("Text5"));
    AssertTrue(shape_of("Text4") != shape_of("Bytes4"));
    AssertTrue(shape_of("Long") == shape_of("LongLong"));
    AssertTrue(shape_of("HasE1") == shape_of("HasE2"));
}

@binary
typedef struct [[gnu::packed]] {
    char  c;
    int   i;
    short v[3];
} Packed;

@binary typedef struct { int none @skip; } Nothing;

@test void odd_layouts(void) {
    Packed        a = {1, -2, {3, 4, 5}}, b;
    unsigned char out[32];
    AssertEq(Packed.deserialize(out, a.serialize(out, sizeof out), &b), 0);
    AssertTrue(b.c == 1 && b.i == -2 && b.v[2] == 5);
    Nothing n = {3}, m;
    AssertEq(n.serialize(out, sizeof out), 8);
    AssertEq(Nothing.deserialize(out, 8, &m), 0);
    AssertEq(m.none, 0);
}

// The helpers for other macros.
typedef struct {
    int   a;
    char *s @owned;
    int   n;
    char *@owned *w @owned(n);
} Plain;

@binary
@destroy
typedef struct {
    int   a;
    char *s @owned;
    int   n;
    char *@owned *w @owned(n);
} Marked;

typedef int   Grid[2][3];
typedef Plain Pair[2];
typedef char *@owned Name;

@test void helper_values(void) {
    unsigned char out[128];
    int           a = -5, b = 0;
    size_t        size = PUT("int", a, out, sizeof out);
    AssertEq(size, 12);
    AssertEq(PUT("int", a, 0, 0), 12);
    AssertEq(GET("int", out, size, &b), 0);
    AssertEq(b, -5);
    AssertEq(GET("int", out, 11, &b), 9);
    AssertEq(GET("unsigned", out, size, (unsigned *)&b), 1);
    Grid grid = {{1, 2, 3}, {4, 5, 6}}, read;
    size      = PUT("Grid", grid, out, sizeof out);
    AssertEq(size, 32);
    AssertEq(GET("Grid", out, size, &read), 0);
    AssertTrue(!memcmp(grid, read, sizeof grid));
    Name name = "me", copy;
    size      = PUT("Name", name, out, sizeof out);
    AssertEq(size, 8 + 1 + 8 + 2);
    AssertEq(GET("Name", out, size, &copy), 0);
    AssertStrEq(copy, "me");
    free(copy);
}

// A second function that uses the same helpers.
@test void helper_reuse(void) {
    unsigned char out[12];
    int           v[2] = {3, 4}, *p = v, b;
    AssertEq(PUT("int", p[1], out, sizeof out), 12);
    AssertEq(GET("int", out, sizeof out, &b), 0);
    AssertEq(b, 4);
}

@test void helper_structs(void) {
    unsigned char out[256], marked[256];
    char         *w[] = {"x", 0};
    Plain         a   = {1, "s", 2, w}, b;
    Marked        m   = {1, "s", 2, w}, c;
    size_t        size = PUT("Plain", a, out, sizeof out);
    AssertEq(m.serialize(marked, sizeof marked), size);
    AssertTrue(!memcmp(out, marked, size));
    AssertEq(PUT("Marked", m, marked, sizeof marked), size);
    AssertTrue(!memcmp(out, marked, size));
    // Nothing is leaked without a destroy.
    for (size_t cut = 0; cut < size; cut++)
        AssertTrue(GET("Plain", out, cut, &b) > 0);
    AssertEq(GET("Plain", out, size, &b), 0);
    AssertTrue(b.a == 1 && b.n == 2 && !b.w[1]);
    AssertStrEq(b.w[0], "x");
    free(b.w[0]);
    free(b.w);
    free(b.s);
    AssertEq(GET("Marked", out, size, &c), 0);
    c.destroy();
    Pair pair = {a, a}, pair_read;
    size      = PUT("Pair", pair, out, sizeof out);
    for (size_t cut = 0; cut < size; cut++)
        AssertTrue(GET("Pair", out, cut, &pair_read) > 0);
}

// Two types with one hash.
typedef struct { long v; } PlainLong;
typedef struct { long long v; } PlainLongLong;

@test void helper_same_shape(void) {
    unsigned char out[16];
    PlainLong     a = {7};
    PlainLongLong b;
    AssertEq(PUT("PlainLong", a, out, sizeof out), 16);
    AssertEq(GET("PlainLongLong", out, sizeof out, &b), 0);
    AssertEq(b.v, 7);
    AssertEq(PUT("PlainLongLong", b, out, sizeof out), 16);
}
