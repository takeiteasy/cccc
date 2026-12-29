// @equals and @hash.
#include <cccc/derive/equality.h>
#include <cccc/methods.h>
#include <cccc/testing.h>
#include <complex.h>
#include <math.h>
#include <string.h>

typedef enum { RED, GREEN = 5 } Color;

@hashable
struct Inner { short s; char tag[4]; };

@hashable
typedef struct {
    char              c;
    long long         big;
    unsigned          flags : 3;
    int               signed_bits : 4;
    int                   : 0;
    _Bool             ok;
    Color             color;
    float             f;
    double            d;
    long double       ld;
    double _Complex   z;
    __int128          wide;
    char              name[8];
    signed char       bytes[3];
    int               grid[2][2];
    struct Inner      in;
    struct Inner      many[2];
    struct { int p; struct { int q; }; };
    struct { int r; } plain;
    const char       *address;
    int             (*call)(int);
    volatile int      v;
    const int         k;
} Everything;

static void fill(Everything *e, int garbage) {
    memset(e, garbage, sizeof *e);
    Everything value = {'c', 1LL << 40, 5, -3, 1, GREEN, 1.5f, -0.5, 2.0L,
                        CMPLX(1, 2), (__int128)1 << 100, "ann", {1, 0, 3},
                        {{1, 2}, {3, 4}}, {7, "ab"}, {{8, "x"}, {9, "y"}},
                        {1, {2}}, {3}, 0, 0, 4, 5};
    e->c = value.c; e->big = value.big; e->flags = value.flags;
    e->signed_bits = value.signed_bits; e->ok = value.ok;
    e->color = value.color; e->f = value.f; e->d = value.d; e->ld = value.ld;
    e->z = value.z; e->wide = value.wide; strcpy(e->name, value.name);
    memcpy(e->bytes, value.bytes, sizeof e->bytes);
    memcpy(e->grid, value.grid, sizeof e->grid);
    e->in.s = 7; strcpy(e->in.tag, "ab");
    e->many[0].s = 8; strcpy(e->many[0].tag, "x");
    e->many[1].s = 9; strcpy(e->many[1].tag, "y");
    e->p = 1; e->q = 2; e->plain.r = 3; e->address = 0; e->call = 0; e->v = 4;
    *(int *)&e->k = 5;
}

@test void padding_is_ignored(void) {
    Everything a, b;
    fill(&a, 0x00);
    fill(&b, 0xff);
    AssertTrue(a == b);
    AssertFalse(a != b);
    AssertTrue(Everything_equals(&a, &b));
    AssertTrue(a.equals(&b));
    AssertTrue(a.hash() == b.hash());
}

static int number(int n) { return n; }

@test void each_member_matters(void) {
    Everything a, b;
#define CHANGE(statement)                                                      \
    fill(&a, 0);                                                               \
    fill(&b, 0);                                                               \
    statement;                                                                 \
    AssertTrue(a != b);                                                        \
    AssertTrue(a.hash() != b.hash())
    CHANGE(b.c = 'd');
    CHANGE(b.big++);
    CHANGE(b.flags = 4);
    CHANGE(b.signed_bits = 3);
    CHANGE(b.ok = 0);
    CHANGE(b.color = RED);
    CHANGE(b.f = 1.25f);
    CHANGE(b.d = 0.5);
    CHANGE(b.ld = 3);
    CHANGE(b.z = CMPLX(1, 3));
    CHANGE(b.z = CMPLX(0, 2));
    CHANGE(b.wide = (__int128)1 << 101);
    CHANGE(b.wide += 1);
    CHANGE(b.name[2] = 'x');
    CHANGE(b.bytes[2] = 4); // past a zero: signed char is no string
    CHANGE(b.grid[1][1] = 5);
    CHANGE(b.in.s = 1);
    CHANGE(b.many[1].tag[0] = 'z');
    CHANGE(b.p = 9);
    CHANGE(b.q = 9);
    CHANGE(b.plain.r = 9);
    CHANGE(b.address = "x");
    CHANGE(b.call = number);
    CHANGE(b.v = 9);
}

@hashable
typedef struct { char a[4], b[4]; } Texts;

@test void strings_stop_at_a_zero(void) {
    Texts a = {"ab", "c"}, b = {"ab", "c"}, full = {"abcd", "c"}, moved = {"a", "bc"};
    b.a[3] = 'z';
    AssertTrue(a == b);
    AssertTrue(a.hash() == b.hash());
    AssertTrue(full == full);
    AssertTrue(a != full);
    AssertTrue(a.hash() != moved.hash());
}

@hashable
typedef struct { double d; float f; } Reals;

@test void zeros_and_nans(void) {
    Reals plus = {0.0, 0.0f}, minus = {-0.0, -0.0f}, nan = {NAN, 0};
    AssertTrue(plus == minus);
    AssertTrue(plus.hash() == minus.hash());
    AssertFalse(nan == nan);
}

@hashable
typedef struct {
    int id;
    int cache @skip("equals");
    union { int i; float f; } either @skip("equals");
    union { int as_int @skip("equals"); float as_float @skip("equals"); };
    _Atomic int uses @skip("equals");
} Skips;

@test void skipped_members(void) {
    Skips a = {.id = 1, .cache = 2}, b = {.id = 1, .cache = 3};
    b.either.i = 4;
    b.as_int   = 5;
    AssertTrue(a == b);
    AssertTrue(a.hash() == b.hash());
    b.id = 2;
    AssertTrue(a != b);
}

// A type's own functions are used, also when only declared so far.
typedef struct { int v; } Digit;
@operator("==")
bool digit_equals(Digit a, Digit b);
@method(hash)
int digit_hash(const Digit *d);

@hashable
typedef struct { Digit one, many[2]; } Digits;

bool digit_equals(Digit a, Digit b) { return a.v % 10 == b.v % 10; }
int  digit_hash(const Digit *d) { return d->v % 10; }

@test void own_functions(void) {
    Digits a = {{3}, {{4}, {5}}}, b = {{13}, {{24}, {35}}}, c = {{3}, {{4}, {6}}};
    AssertTrue(a == b);
    AssertTrue(a.hash() == b.hash());
    AssertTrue(a != c);
}

@hashable
typedef struct Item {
    const char  *name @content;
    char        *owned @owned;
    int         *v @owned(n);
    unsigned     n;
    const char  *raw @content(size);
    short        size;
    struct Item *next @owned;
    const Digit *digit @content;
    const char  *address;
} Item;

@test void content_not_address(void) {
    char  n1[] = "ann", n2[] = "ann", o1[] = "bob", o2[] = "bob";
    int   v1[] = {1, 2}, v2[] = {1, 2};
    char  r1[] = "x\0y", r2[] = "x\0y";
    Item  end1 = {.n = 0}, end2 = {.n = 0};
    Digit d1 = {3}, d2 = {13};
    Item  a = {n1, o1, v1, 2, r1, 3, &end1, &d1, 0};
    Item  b = {n2, o2, v2, 2, r2, 3, &end2, &d2, 0};
    AssertTrue(a == b);
    AssertTrue(a.hash() == b.hash());
#define DIFFERS(change, undo)                                                  \
    change;                                                                    \
    AssertTrue(a != b);                                                        \
    AssertTrue(b != a);                                                        \
    AssertTrue(a.hash() != b.hash());                                          \
    undo;                                                                      \
    AssertTrue(a == b)
    DIFFERS(n2[2] = 'x', n2[2] = 'n');
    DIFFERS(o2[0] = 'r', o2[0] = 'b');
    DIFFERS(v2[1] = 3, v2[1] = 2);
    DIFFERS(r2[2] = 'z', r2[2] = 'y');
    DIFFERS(end2.n = 1; end2.v = v2, end2.n = 0; end2.v = 0);
    DIFFERS(d2.v = 4, d2.v = 3);
    DIFFERS(b.n = 1, b.n = 2);
    DIFFERS(b.v = 0, b.v = v2);
    DIFFERS(b.name = 0, b.name = n2);
    DIFFERS(b.next = 0, b.next = &end2);
    DIFFERS(b.address = "p", b.address = 0);
}

@test void same_pointer_other_length(void) {
    int  v[] = {1, 2};
    Item a = {.v = v, .n = 1}, b = {.v = v, .n = 2};
    AssertTrue(a != b);
}

// A length counts even when its member is left out, and a negative one is none.
@hashable
typedef struct {
    int *v @content(n);
    int  n @skip("equals");
} Hidden;

@test void hidden_length(void) {
    int    v[] = {1, 1}, w[] = {1, 1};
    Hidden a = {v, 1}, b = {w, 2}, c = {v, -1}, d = {w, -1};
    AssertTrue(a != b);
    AssertTrue(a.hash() != b.hash());
    AssertTrue(c == d);
}

// The struct a member points to may come later.
typedef struct Late Late;
@hashable
typedef struct { int v; Late *late @owned; } Early;
@hashable
struct Late { int w; Early *back @owned; };

@test void forward_declared(void) {
    Late  l1 = {1, 0}, l2 = {1, 0};
    Early a = {1, &l1}, b = {1, &l2}, back = {2, 0};
    AssertTrue(a == b);
    AssertTrue(a.hash() == b.hash());
    l2.back = &back;
    AssertTrue(a != b);
}

// Names in the file do not reach the generated code.
#define i0 broken
#define h broken
#define __cccc_text_equals broken
@hashable
typedef struct { int a[2]; char h[4]; int hash; int equals; } Names;
#undef h

@test void names_do_not_clash(void) {
    Names a = {{1, 2}}, b = {{1, 2}};
    AssertTrue(a == b);
    AssertTrue(Names_hash(&a) == Names_hash(&b));
}

@hashable
struct Nothing {};

@test void empty(void) {
    struct Nothing a, b;
    AssertTrue(a == b);
    AssertTrue(a.hash() == b.hash());
}
