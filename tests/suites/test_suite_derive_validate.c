// @validate, @clamp and @range, and reading values that are out of range.
#include <cccc/constructors.h>
#include <cccc/derive.h>
#include <cccc/methods.h>
#include <cccc/testing.h>
#include <limits.h>
#include <math.h>

enum { MOST = 9 };
typedef enum { LOW = 1, MID, HIGH } Level;
typedef enum : signed char { COLD = -2, MILD = 0, WARM = 2 } Heat;

typedef struct {
    int level @range(0, 5);
} Inner; // no mark of its own

@validate
@clamp
@binary
@json
@text
@lifecycle
typedef struct Cfg {
    int                port @range(1, 65535);
    float              gain @range(0, 0.1);
    int                bits : 4 @range(-3, 3);
    unsigned           flag : 3 @range(1, 6);
    Level              lvl @range(LOW, MID);
    Heat               heat @range(COLD, MILD);
    short              grid[2][2] @range(0, 100);
    Inner              inner, two[2];
    struct {
        double ratio @range(-1.5, 1.5);
    };
    int                n @range(0, 3);
    int               *v @owned(n) @range(-1, MOST);
    unsigned long long big @range(1, ULLONG_MAX - 1);
    long long          deep @range(LLONG_MIN + 1, LLONG_MAX - 1);
    double             plain;
    struct Cfg        *next @owned;
} Cfg;

static Cfg make(void) {
    Cfg c = {.port = 80, .gain = 0.1f, .bits = 3, .flag = 1, .lvl = MID,
             .grid = {{1, 2}, {3, 100}}, .ratio = -1.5, .n = 3, .big = 5};
    c.v    = malloc(3 * sizeof *c.v);
    c.v[0] = -1;
    c.v[1] = 2;
    c.v[2] = MOST;
    return c;
}

// What validate says is in c, and that reading c back agrees. Ends c.
static const char *wrong(Cfg c) {
    const char *name = c.validate();
    char        text[1500];
    Cfg         d = {.port = 77};
    long        at[3];
    c.to_json(text, sizeof text);
    at[0] = Cfg.from_json(text, &d);
    if (!at[0])
        d.destroy();
    c.to_string(text, sizeof text);
    at[1] = Cfg.from_string(text, &d);
    if (!at[1])
        d.destroy();
    size_t size = c.serialize(text, sizeof text);
    at[2]       = Cfg.deserialize(text, size, &d);
    if (!at[2])
        d.destroy();
    for (int i = 0; i < 3; i++)
        if (name ? at[i] <= 0 || d.port != 77 : at[i] != 0)
            name = "a reader disagrees";
    c.clamp();
    if (c.validate())
        name = "clamp left something";
    c.destroy();
    return name;
}

#define WRONG(name, change)                                                    \
    do {                                                                       \
        Cfg c = make();                                                        \
        change;                                                                \
        AssertStrEq(wrong(c), name);                                           \
    } while (0)
#define RIGHT(change)                                                          \
    do {                                                                       \
        Cfg c = make();                                                        \
        change;                                                                \
        AssertTrue(!wrong(c));                                                 \
    } while (0)

@test void both_ends_are_in_range(void) {
    RIGHT();
    RIGHT(c.port = 1);
    RIGHT(c.port = 65535);
    RIGHT(c.gain = 0);
    RIGHT(c.bits = -3);
    RIGHT(c.flag = 6);
    RIGHT(c.lvl = LOW);
    RIGHT(c.heat = COLD);
    RIGHT(c.ratio = 1.5);
    RIGHT(c.big = 1);
    RIGHT(c.big = ULLONG_MAX - 1);
    RIGHT(c.deep = LLONG_MIN + 1);
    RIGHT(c.deep = LLONG_MAX - 1);
    RIGHT(c.plain = 1e300);
}

@test void beyond_them_is_not(void) {
    WRONG("port", c.port = 0);
    WRONG("port", c.port = 65536);
    WRONG("port", c.port = INT_MIN);
    WRONG("gain", c.gain = -0.001f);
    WRONG("gain", c.gain = nextafterf(0.1f, 1));
    WRONG("gain", c.gain = NAN);
    WRONG("bits", c.bits = -4);
    WRONG("flag", c.flag = 0);
    WRONG("flag", c.flag = 7);
    WRONG("lvl", c.lvl = HIGH);
    WRONG("lvl", c.lvl = (Level)0);
    WRONG("heat", c.heat = WARM);
    WRONG("ratio", c.ratio = 1.6);
    WRONG("big", c.big = 0);
    WRONG("big", c.big = ULLONG_MAX);
    WRONG("deep", c.deep = LLONG_MIN);
    WRONG("deep", c.deep = LLONG_MAX);
}

@test void inside_arrays_structs_and_pointers(void) {
    WRONG("grid[][]", c.grid[1][1] = 101);
    WRONG("inner.level", c.inner.level = 6);
    WRONG("two[].level", c.two[1].level = -1);
    WRONG("v[]", c.v[2] = MOST + 1);
    WRONG("v[]", c.v[0] = -2);
    WRONG("next", c.next = malloc(sizeof(Cfg)); *c.next = make();
          c.next->port = 0);
    RIGHT(c.next = malloc(sizeof(Cfg)); *c.next = make());
    RIGHT(free(c.v); c.v = 0; c.n = 0);
}

@test void clamp_goes_to_the_nearest_end(void) {
    Cfg c   = make();
    c.port  = 70000;
    c.gain  = NAN;
    c.bits  = -4;
    c.lvl   = (Level)7;
    c.ratio = INFINITY;
    c.big   = ULLONG_MAX;
    c.deep  = LLONG_MIN;
    c.v[1]  = 50;
    c.two[0].level = -8;
    c.clamp();
    AssertTrue(c.port == 65535 && c.gain == 0 && c.bits == -3 && c.lvl == MID);
    AssertTrue(c.ratio == 1.5 && c.big == ULLONG_MAX - 1);
    AssertTrue(c.deep == LLONG_MIN + 1 && c.v[1] == MOST && !c.two[0].level);
    c.destroy();
}

@json
@text
@destroy
@validate
@binary
typedef struct {
    int     n @range(1, 3);
    int    *v @owned(n);
    int     more @range(0, 100) = 50;
    __int128 wide @skip("json") @range(-5, 5);
} List;

// Where the number that is wrong starts, in any order and form.
@test void positions(void) {
    List l = {0};
    AssertEq(List.from_json("{\"n\":2,\"v\":[1,2]}", &l), 0);
    AssertTrue(l.more == 50);
    l.destroy();
    AssertEq(List.from_json("{\"more\":101,\"v\":[1]}", &l), 9);
    AssertEq(List.from_json("{\"more\": -1,\"v\":[1]}", &l), 10);
    AssertEq(List.from_json("{\"n\":0,\"v\":[]}", &l), 6);
    AssertEq(List.from_json("{\"v\":[],\"n\":0}", &l), 13);
    // The array gives the length, too many elements for it.
    AssertEq(List.from_json("{\"v\":[1,2,3,4]}", &l), 15);
    AssertEq(List.from_json("{\"v\":[1,2,3]}", &l), 0);
    AssertEq(l.n, 3);
    l.destroy();
    AssertEq(List.from_string("List { n = 1, v = { 1 }, more = 1, wide = -6 }",
                              &l), 43);
    AssertEq(List.from_string("List { n = 1, v = { 1 }, more = 1, wide = -5 }",
                              &l), 0);
    l.destroy();
}

@binary
@destroy
typedef struct {
    long   n;
    float *v @owned(n) @range(-1, 1);
    int    a[3] @range(0, 9);
} Bulk;

@test void positions_in_copied_arrays(void) {
    float         v[4] = {1, -1, 0.5f, 1};
    Bulk          b    = {4, v, {1, 2, 3}}, r = {0};
    unsigned char bytes[100];
    size_t        size = b.serialize(bytes, sizeof bytes);
    AssertEq(Bulk.deserialize(bytes, size, &r), 0);
    r.destroy();
    size_t first = size - 3 * sizeof(int);
    v[2] = 1.5f;
    b.serialize(bytes, sizeof bytes);
    AssertEq(Bulk.deserialize(bytes, size, &r), (long)(first - 2 * 4 + 1));
    v[2]   = 0;
    b.a[1] = 10;
    b.serialize(bytes, sizeof bytes);
    AssertEq(Bulk.deserialize(bytes, size, &r), (long)(first + 4 + 1));
}

typedef struct {
    int low, high;
} Span;

@method(validate) const char *span_validate(const Span *s) {
    return s->low <= s->high ? 0 : "low";
}
@method(clamp) void span_clamp(Span *s) {
    if (s->low > s->high)
        s->low = s->high;
}

@validate
typedef struct {
    int a @range(0, 1);
} Marked;

@validate
@clamp
typedef struct {
    Span   spans[2];
    struct {
        Span   s;
        Marked m;
    } in;
    int    out @skip("validate") @range(0, 1);
    int    not @skip @range(0, 1);
    union {
        int   i;
        float f;
    };
    _Atomic int busy;
} Outer;

@test void functions_of_your_own(void) {
    Outer o = {.out = 5, .not = 5};
    AssertTrue(!o.validate());
    o.spans[1].low = 1;
    AssertStrEq(o.validate(), "spans[]");
    o.clamp();
    AssertTrue(!o.validate() && !o.spans[1].low && o.out == 5 && o.not == 5);
    o.in.s.low = 1;
    AssertStrEq(o.validate(), "in.s");
    o.in.s.low = 0;
    o.in.m.a   = 2;
    AssertStrEq(o.validate(), "in.m.a");
    o.clamp();
    AssertEq(o.in.m.a, 1);
}

// Structs that lead to each other, one defined after the other.
typedef struct Pet Pet;
@validate
@clamp
typedef struct Owner {
    int  age @range(0, 150);
    Pet *pet @content;
} Owner;
@validate
@clamp
struct Pet {
    int    legs @range(0, 4);
    Owner *owner @content;
};

@test void in_a_circle(void) {
    Pet   pet   = {4, 0};
    Owner owner = {30, &pet}, other = {200, 0};
    AssertTrue(!owner.validate() && !pet.validate());
    pet.owner = &other;
    AssertStrEq(pet.validate(), "owner.age");
    AssertStrEq(owner.validate(), "pet");
    pet.legs = 9;
    AssertStrEq(pet.validate(), "legs");
    owner.clamp();
    AssertTrue(!owner.validate() && pet.legs == 4 && other.age == 150);
}

@validate
@clamp
@text
typedef struct {
    char                 c @range('a', 'z');
    unsigned char        b[3] @range(0, 200);
    __int128             big @range(-5, 5);
    unsigned _BitInt(100) wide @range(1, 7);
    _BitInt(5)           small @range(-15, 15);
    _Float16             half @range(0, 1);
    long double          l @range(0, 1);
    const int            fixed @range(0, 1) @skip("validate");
} Kinds;

@test void every_kind_of_number(void) {
    Kinds good = {'a', {0, 200, 1}, -5, 7, -15, 1, 0.5L, 9}, k;
    char  text[300];
    AssertTrue(!good.validate());
#define KIND(field, value)                                                     \
    memcpy((void *)&k, &good, sizeof k);                                       \
    k.field = value;                                                           \
    AssertTrue(k.validate() && !strncmp(k.validate(), #field, 1));             \
    k.clamp();                                                                 \
    AssertTrue(!k.validate())
    KIND(c, 'A');
    KIND(b[2], 201);
    KIND(big, 6);
    KIND(big, -((__int128)1 << 100));
    KIND(wide, 0);
    KIND(wide, (unsigned _BitInt(100))1 << 80);
    KIND(small, -16);
    KIND(half, 2);
    KIND(l, -0.5L);
    AssertEq(Kinds.from_string("Kinds { c = 'a' }", &k) > 0, 1);
    good.to_string(text, sizeof text);
}
