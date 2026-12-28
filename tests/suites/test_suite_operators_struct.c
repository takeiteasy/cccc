#include <cccc/methods.h>
#include <cccc/operators.h>
#include <cccc/testing.h>

typedef struct Num {
    int n;
    bool operator==(const Num *a, const Num *b) { return a->n == b->n; }
    Num operator+(Num a, Num b) { return (Num){a.n + b.n}; }
    inline Num operator+(Num a) { return a; }
    Num operator-(Num a, int b) { return a + (Num){-b}; }
    Num operator-(Num a); // defined below
    int operator <=> (Num a, Num b) { return (a.n > b.n) - (a.n < b.n); }
    int *operator[](Num *a, int i) { return &a->n + i; }
    Num operator*(int (*f)(int, int), Num a) { return (Num){f(a.n, 2)}; }
    int operator!(Num a) { return !a.n; }
    int get(const Num *self) { return self->n; }
} Num;

Num Num_operator_neg(Num a) { return (Num){-a.n}; }

[[cccc::test]] void test_uses(void) {
    Num a = {20}, b = {1};
    a += b;
    Assert(a == (Num){21} && a != b && a > b);
    a[0] += 1;
    AssertEq((a - 2).get(), 20);
    AssertEq((-a).n, -22);
    AssertEq((+a).n, 22);
    Assert(!(Num){0} && !!a);
}

static int product(int a, int b) { return a * b; }

[[cccc::test]] void test_parameter_with_a_comma(void) {
    AssertEq((product * (Num){4}).n, 8);
}

[[cccc::test]] void test_called_by_name(void) {
    Num (*add)(Num, Num) = Num_operator_add;
    AssertEq(add((Num){1}, (Num){2}).n, 3);
    AssertEq(Num_operator_cmp((Num){1}, (Num){2}), -1);
    AssertEq(*Num_operator_index(&(Num){5}, 0), 5);
}

#define BITS(op) \
    Bits operator op(Bits a, Bits b) { return (Bits){a.b op b.b}; }
typedef struct {
    unsigned b;
    BITS(%) BITS(/) BITS(&) BITS(|) BITS(^) BITS(<<) BITS(>>)
    Bits operator~(Bits a) { return (Bits){~a.b}; }
    bool operator<(Bits a, Bits b) { return a.b < b.b; }
    bool operator<=(Bits a, Bits b) { return a.b <= b.b; }
    bool operator>(Bits a, Bits b) { return a.b > b.b; }
    bool operator>=(Bits a, Bits b) { return a.b >= b.b; }
    bool operator!=(Bits a, Bits b) { return a.b != b.b; }
} Bits;

[[cccc::test]] void test_every_symbol(void) {
    Bits a = {13}, b = {3};
    AssertEq((a % b).b, 1);
    AssertEq((a / b).b, 4);
    AssertEq((a & b).b, 1);
    AssertEq((a | b).b, 15);
    AssertEq((a ^ b).b, 14);
    AssertEq((a << b).b, 104);
    AssertEq((a >> b).b, 1);
    AssertEq((~a).b, ~13u);
    Assert(b < a && b <= a && a > b && a >= b && a != b);
}

union Word {
    int   i;
    float f;
    union Word operator*(union Word a, int k) { return (union Word){a.i * k}; }
};

struct Outer {
    struct Inner {
        int n;
        struct Inner operator+(struct Inner a, struct Outer *o);
    } in;
    struct Outer operator+(struct Outer a, int b) {
        a.in.n += b;
        return a;
    }
};
struct Inner Inner_operator_add(struct Inner a, struct Outer *o) {
    return (struct Inner){a.n + o->in.n};
}

[[cccc::test]] void test_tags_and_nesting(void) {
    AssertEq(((union Word){4} * 3).i, 12);
    struct Outer o = {{1}};
    o += 4;
    AssertEq((o.in + o).n, 10);
}

typedef struct {
    int operator;
    int x;
} Plain;
typedef struct {
    int operator[3];
    int operator2 : 3, (*call)(int);
} Array;

[[cccc::test]] void test_member_named_operator(void) {
    Plain p = {1, 2};
    Array a = {{1, 2, 3}};
    AssertEq(p.operator + a.operator[2], 4);
}
