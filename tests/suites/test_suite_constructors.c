// T(...) builds a struct or union, and @ctor names the function it calls.
#include <cccc/constructors.h>
#include <cccc/testing.h>
#include <string.h>
#pragma cccc suite begin "constructors"

typedef struct {
    int x, y;
} Vec2;

typedef struct {
    Vec2 from, to;
} Line;

typedef struct {
    int         id;
    char        name[8];
    int         tags[3];
    const char *note;
} Item;

typedef const Vec2 ConstVec2;

Vec2 origin    = Vec2(3, 4);
Line diagonal  = Line(Vec2(0, 1), Vec2(.y = 5, .x = 6));
Item file_item = Item(7, "abc", {1, 2, 3}, "note");
Vec2 table[]   = {Vec2(1, 2), Vec2(3, 4), [3] = Vec2(5, 6)};
Vec2 *global_ptr = &Vec2(8, 9);

static int sum(Vec2 v) {
    return v.x * 10 + v.y;
}

[[cccc::test]]
void positional_and_keyed(void) {
    Vec2 a = Vec2(4, 2);
    AssertEq(sum(a), 42);
    AssertEq(sum(Vec2(.y = 2, .x = 4)), 42);
    AssertEq(sum(Vec2(4, .y = 2)), 42);
    a = Vec2(a.y, a.x);
    AssertEq(sum(a), 24);
    AssertEq(Vec2(1, 2).y, 2);
    AssertEq((&Vec2(1, 2))->y, 2);
}

[[cccc::test]]
void file_scope(void) {
    static Vec2 local = Vec2(1, 2);
    static Line line  = Line(Vec2(1, 2), {3, 4});
    AssertEq(sum(origin), 34);
    AssertEq(sum(diagonal.from), 1);
    AssertEq(sum(diagonal.to), 65);
    AssertEq(file_item.tags[2], 3);
    AssertEq(strcmp(file_item.name, "abc"), 0);
    AssertEq(sum(table[1]), 34);
    AssertEq(sum(table[2]), 0);
    AssertEq(sum(table[3]), 56);
    AssertEq(sum(*global_ptr), 89);
    AssertEq(sum(local), 12);
    AssertEq(sum(line.to), 34);
}

[[cccc::test]]
void nested_values(void) {
    Vec2 v    = Vec2(7, 8);
    Line line = Line(v, Vec2(v.y, v.x));
    AssertEq(sum(line.from), 78);
    AssertEq(sum(line.to), 87);
    Item item = Item(.note = "n", .tags = {[1] = 5}, .name = {'a'}, .id = 1);
    AssertEq(item.tags[1], 5);
    AssertEq(item.name[1], 0);
    ConstVec2 c = ConstVec2(1, 2);
    AssertEq(c.y, 2);
}

[[cccc::test]]
void in_parentheses(void) {
    int x = 3;
    AssertEq((Vec2(x, 4)).y, 4);
    AssertEq((int)sizeof(Vec2(x, x)), 8);
    AssertEq((int)sizeof Vec2(1, 2), 8);
    AssertEq((int)sizeof(Vec2(*)(void)), (int)sizeof(void *));
    typeof(Vec2(x, 1)) t = {5, 6};
    AssertEq(t.y, 6);
    AssertEq(_Generic(Vec2(1, 2), Vec2: 1, default: 0), 1);
    AssertEq(_Generic((Vec2(*)(Vec2(a)))0, Vec2(*)(Vec2): 1, default: 0), 1);
    AssertEq((Line(Vec2(1, 2), Vec2(x, x))).to.y, 3);
}

[[cccc::test]]
void statements(void) {
    Vec2(v);
    v = Vec2(1, 2);
    Vec2(w) = {3, 4}, (*p) = &w;
    Vec2(1, 2);
    Vec2(v.x, 2).y;
    for (Vec2(i) = Vec2(0, 1); i.x < 1; i.x++)
        AssertEq(i.y, 1);
    AssertEq(sum(*p), 34);
    AssertEq(sum(v), 12);
    int Vec2 = 5; // hides the type
    AssertEq((Vec2), 5);
}

typedef struct {
    int kind;
    union {
        struct {
            float w, h;
        };
        int radius;
    };
    unsigned     flag : 1;
    unsigned     : 3;
    const int    mode : 4;
    int          rest[];
} Shape;

typedef union {
    int   i;
    float f;
} Number;

typedef union {
    struct {
        float x, y;
    };
    float v[2];
} Pair;

[[cccc::test]]
void anonymous_members(void) {
    Shape s = Shape(1, 2, 3, 1, 5);
    Assert(s.w == 2 && s.h == 3);
    Assert(s.flag == 1 && s.mode == 5);
    Shape c = Shape(2, .radius = 9, .flag = 0, .mode = 1);
    AssertEq(c.radius, 9);
    AssertEq(c.mode, 1);
    AssertEq(Number(3).i, 3);
    Assert(Number(.f = 1.5f).f == 1.5f);
    Assert(Pair(1, 2).v[1] == 2);
    Assert(Pair(.v = {3, 4}).y == 4);
    Assert(Pair(.y = 4, .x = 3).v[0] == 3);
}

enum { START = 5 };
static int calls;
static int next_call(void) {
    return ++calls;
}

typedef struct {
    int  id, level = START, serial = next_call();
    char name[8] = "none";
    int  tags[2] @default({7, 8});
    Vec2 pos       = Vec2(1, 2);
    int  small : 4 = 3;
    int  last;
} Config;

typedef struct {
    union {
        int   count;
        float ratio = 0.5f;
    };
    union {
        int a;
        int b = 2;
    } named = {.b = 4};
} Choice;

[[cccc::test]]
void defaults(void) {
    int    START = 99, level = 1; // a default does not see these
    Config c     = Config(1, .last = 6);
    AssertEq(c.level, 5);
    AssertEq(strcmp(c.name, "none"), 0);
    AssertEq(c.tags[1], 8);
    AssertEq(sum(c.pos), 12);
    AssertEq(c.small, 3);
    AssertEq(c.last, 6);
    int before = calls;
    AssertEq(Config(1, .last = 0).serial, before + 1);
    AssertEq(Config(1, .last = 0, .serial = 7).serial, 7);
    AssertEq(calls, before + 1);
    AssertEq(Config(1, START, level, "x", {}, {}, 0, 2).level, 99);
    // Nothing but T(...) uses them.
    Config plain = {1};
    AssertEq(plain.level, 0);
    AssertEq(((Config){}).small, 0);

    Choice d = Choice();
    Assert(d.ratio == 0.5f);
    AssertEq(d.named.b, 4);
    AssertEq(Choice(3).count, 3);
}

[[cccc::test]]
void local_type(void) {
    typedef struct {
        int a = 40, b @default(2);
    } Local;
    AssertEq(Local().a + Local().b, 42);
    AssertEq(Local(.b = 3).b, 3);
}

typedef struct {
    float r, i;
} Polar;
typedef Polar       PolarAlias;
typedef const Polar ConstPolar;

@ctor Polar polar_make(int turns, float len @default(turns + 1));

static float before_definition(void) {
    return Polar(1).i;
}

Polar polar_make(int turns, float len) {
    return (Polar){turns, len};
}

[[cccc::test]]
void constructor_function(void) {
    Assert(before_definition() == 2);
    Polar p = Polar(3, 4);
    Assert(p.r == 3 && p.i == 4);
    Assert(Polar(5).i == 6);
    Assert(Polar(.len = 1, .turns = 2).r == 2);
    Assert((PolarAlias(5)).i == 6);
    Assert(ConstPolar(7).i == 8);
    AssertEq((int)sizeof(Polar(1, 2)), 8);
}

#define Boxed(v) Box((v), 1)
typedef struct {
    int value, tag;
} Box;

[[cccc::test]]
void from_macros(void) {
    AssertEq(Boxed(5).value + Boxed(2).tag, 6);
}

typedef int Word;
static Vec2 from_ints(int a, ...) {
    return Vec2(a, 0);
}

// Whatever C reads as a type name stays one.
[[cccc::test]]
void type_names(void) {
    typeof(Vec2(int, ...)) *variadic = from_ints;
    AssertEq(variadic(3).x, 3);
    Word x = 4;
    static_assert(_Generic((typeof(Vec2()) *)0, Vec2 (*)(void): 1, default: 0));
    static_assert(_Generic((Vec2(*)(void))0, Vec2 (*)(void): 1, default: 0));
    static_assert(_Generic((typeof(Vec2(const Word *)) *)0,
                  Vec2 (*)(const int *): 1, default: 0));
    static_assert(_Generic((typeof(Vec2(Word[3], Vec2 v)) *)0,
                  Vec2 (*)(int *, Vec2): 1, default: 0));
    static_assert(_Generic((typeof(Vec2(Word (*)(int))) *)0,
                  Vec2 (*)(int (*)(int)): 1, default: 0));
    AssertEq((Vec2(x, 1)).x, 4);
    AssertEq((Vec2((Word)x, 1)).x, 4);
    AssertEq((Vec2(-1, *&x)).y, 4);
    static_assert(sizeof(Vec2(1, 2)) == sizeof(Vec2));
    Vec2(declared) = {1, 2};
    Vec2(*pointer) = &declared;
    AssertEq(pointer->y, 2);
}

// The search for a type name must not double at each level.
#define TEN(x) Vec2(Vec2(Vec2(Vec2(Vec2(Vec2(Vec2(Vec2(Vec2(Vec2(x))))))))))
#define FORTY(x) TEN(TEN(TEN(TEN(x))))
[[cccc::test]]
void deep_nesting(void) {
    static_assert(sizeof(typeof(FORTY(int)) *) == sizeof(void *));
}

#pragma cccc suite end
