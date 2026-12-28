// C operators on structs and unions, bound with [[cccc::operator("+")]].
#include <cccc/operators.h>
#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
#include <string.h>

typedef struct {
    float x, y;
} Vec;

@operator("+")
static Vec vec_add(Vec a, Vec b) { return (Vec){a.x + b.x, a.y + b.y}; }

@operator("-")
static Vec vec_sub(const Vec *a, const Vec *b) {
    return (Vec){a->x - b->x, a->y - b->y};
}

@operator("*")
static Vec vec_scale(Vec v, float k) { return (Vec){v.x * k, v.y * k}; }

@operator("-")
static Vec vec_neg(Vec v) { return (Vec){-v.x, -v.y}; }

@operator("+")
static Vec vec_abs(Vec v) {
    return (Vec){v.x < 0 ? -v.x : v.x, v.y < 0 ? -v.y : v.y};
}

@operator("!")
static bool vec_is_zero(const Vec *v) { return v->x == 0 && v->y == 0; }

@operator("==")
static bool vec_eq(const Vec *a, const Vec *b) {
    return a->x == b->x && a->y == b->y;
}

@operator("<=>")
static int vec_cmp(Vec a, Vec b) { return (a.x > b.x) * 5 - (a.x < b.x) * 7; }

[[cccc::test]]
void arithmetic(void) {
    Vec a = {1, 2}, b = {3, 4};
    Assert(a + b * 2 == ((Vec){7, 10}));
    Assert(a + b * 2.0 - b == ((Vec){4, 6}));
    Assert(-a == ((Vec){-1, -2}));
    Assert(+-a == a);
    Assert(!(Vec){});
    Assert(!!a);
    AssertEq((a - (Vec){1, 1}).y, 1);
    const Vec one = {1, 1};
    AssertEq((one + one - one).x, 1);
    AssertEq(sizeof(a + b), sizeof(Vec));
    typeof(a + b) typed = {3};
    auto sum = typed + b;
    AssertEq(sum.x, 6);
}

[[cccc::test]]
void comparisons(void) {
    Vec a = {1, 2}, b = {3, 4};
    Assert(a == a && !(a != a) && a != b);
    Assert(a < b && a <= b && !(a > b) && !(a >= b));
    AssertEq(a <=> b, -7);
    AssertEq(b <=> a, 5);
}

typedef struct {
    int n;
} Num;

@operator("+")
static Num num_add(Num a, int k) { return (Num){a.n + k}; }
@operator("-")
static Num num_sub(Num a, int k) { return (Num){a.n - k}; }
@operator("+")
static Num num_add_long(Num a, long k) { return (Num){a.n + (int)k * 100}; }
@operator("-")
static Num num_rsub(int k, Num a) { return (Num){k - a.n}; }
@operator("%")
static Num num_mod(Num a, Num b) { return (Num){a.n % b.n}; }
@operator("/")
static Num num_div(Num a, Num b) { return (Num){a.n / b.n}; }
@operator("&")
static Num num_and(Num a, Num b) { return (Num){a.n & b.n}; }
@operator("|")
static Num num_or(Num a, Num b) { return (Num){a.n | b.n}; }
@operator("^")
static Num num_xor(Num a, Num b) { return (Num){a.n ^ b.n}; }
@operator("<<")
static Num num_shl(Num a, int k) { return (Num){a.n << k}; }
@operator(">>")
static Num num_shr(Num a, int k) { return (Num){a.n >> k}; }
@operator("~")
static Num num_not(Num a) { return (Num){~a.n}; }

[[cccc::test]]
void every_other_operator(void) {
    Num a = {13}, b = {5};
    AssertEq((a % b).n, 3);
    AssertEq((a / b).n, 2);
    AssertEq((a & b).n, 13 & 5);
    AssertEq((a | b).n, 13 | 5);
    AssertEq((a ^ b).n, 13 ^ 5);
    AssertEq((a << 2).n, 52);
    AssertEq((a >> 2).n, 3);
    AssertEq((~a).n, ~13);
    a <<= 1;
    a %= b;
    AssertEq(a.n, 1);
}

[[cccc::test]]
void exact_match_first(void) {
    Num a = {1};
    AssertEq((a + 2).n, 3);
    AssertEq((a + 2L).n, 201);
    AssertEq((a - (char)1).n, 0); // converts to int
    AssertEq((10 - a).n, 9);
}

[[cccc::test]]
void updates(void) {
    Num a = {5};
    Num old = a++;
    AssertEq(old.n, 5);
    AssertEq(a.n, 6);
    AssertEq((++a).n, 7);
    old = a--;
    AssertEq(old.n, 7);
    AssertEq((--a).n, 5);

    // The target is evaluated once.
    Num list[3] = {{1}, {2}, {3}}, *next = list;
    *next++ += 5;
    AssertEq(list[0].n, 6);
    AssertEq(next - list, 1);
    (*next++)++;
    AssertEq(list[1].n, 3);
    AssertEq(next - list, 2);

    Vec v = {1, 1};
    v += (Vec){1, 2};
    v *= 3;
    v -= v;
    Assert(!v);
}

static int order[8], calls;
static Vec traced(int id, Vec v) {
    order[calls++] = id;
    return v;
}

[[cccc::test]]
void left_operand_first(void) {
    calls = 0;
    Vec a = {1, 1};
    Vec sum = traced(1, a) + traced(2, a) - traced(3, a);
    AssertEq(sum.x, 1);
    AssertEq(order[0] * 100 + order[1] * 10 + order[2], 123);
    Num n = {1};
    AssertEq((n + (n.n = 9)).n, 10); // n is read before the assignment
}

typedef struct {
    int len, items[4];
} List;

@operator("[]")
static int *list_at(List *l, int i) { return &l->items[i]; }

typedef struct {
    const char *keys[2];
    int         values[2];
} Map;

@operator("[]")
static int *map_get(Map *m, const char *key) {
    return &m->values[strcmp(m->keys[0], key) != 0];
}

[[cccc::test]]
void subscripts(void) {
    List l = {4, {1, 2, 3, 4}};
    l[2] = 9;
    l[1]++;
    l[0] += 10;
    AssertEq(l.items[2], 9);
    AssertEq(l.items[1], 3);
    AssertEq(l[0], 11);
    Assert(&l[3] == l.items + 3);
    List many[2] = {l, l}, *p = many;
    AssertEq(p[1][0], 11);

    Map  m      = {{"a", "b"}, {1, 2}};
    char name[] = "b";
    m["b"]      = 7;
    m[name]++;
    AssertEq(m["a"], 1);
    AssertEq(m["b"], 8);
}

typedef union {
    int   i;
    float f;
} Bits;

@operator("^")
static Bits bits_xor(Bits a, Bits b) { return (Bits){a.i ^ b.i}; }

[[cccc::test]]
void unions(void) {
    Bits b = {6};
    b ^= (Bits){3};
    AssertEq(b.i, 5);
}

[[cccc::test]]
void blocks_and_generic(void) {
    Num a = {1};
    Num (^plus)(void) = ^{ return a + 40; };
    AssertEq(plus().n, 41);
    AssertEq(_Generic(a + 1, Num: 1, default: 0), 1);
    AssertEq(({ Num t = a + 1; t.n; }), 2);
}

[[cccc::test]]
void atomic_operands(void) {
    _Atomic Vec shared = {2, 2};
    AssertEq((shared + shared - shared).x, 2);
}

// The type of a comptime call is known once it expands.
[[cccc::comptime]]
Node *made(void) { return Quote("(Vec){1, 2}"); }

[[cccc::comptime]]
Node *made_list(void) { return Quote("(List){1, {8, 9}}"); }

[[cccc::test]]
void comptime_calls_as_operands(void) {
    Vec a = {1, 2}, b = {3, 4};
    AssertEq((a + made()).x, 2);
    Vec v = made() + a;
    AssertEq(v.x, 2);
    v = made() * 2;
    AssertEq(v.y, 4);
    v = -made();
    AssertEq(v.x, -1);
    Assert(made() == a && made() != b && b > made() && made() <= b);
    Assert(!(made() >= b) && !!made());
    AssertEq(made() <=> b, -7);
    v += made();
    AssertEq(v.x, 0);
    int item = made_list()[1];
    AssertEq(item, 9);
    int not = !made();
    AssertEq(not, 0);
}

// Comptime code has overloads of its own.
#pragma cccc comptime begin
typedef struct {
    int v;
} Digits;

[[cccc::operator("+")]]
static Digits join(Digits a, Digits b) { return (Digits){a.v * 10 + b.v}; }
#pragma cccc comptime end

[[cccc::comptime]]
Node *joined(void) {
    Digits d = {4};
    d += (Digits){2};
    return MakeIntLiteral(d.v);
}

[[cccc::comptime]]
Node *sum_of(Node *a, Node *b) { return Quote("($1 + $2).x", a, b); }

[[cccc::test]]
void in_comptime_code_and_templates(void) {
    AssertEq(joined(), 42);
    Vec a = {20}, b = {22};
    AssertEq(sum_of(a, b), 42);
}
