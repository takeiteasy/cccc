// CCCC_FLAGS: --testing
// User-defined operators, `^^` and `<=>`.

#include <cccc/operators.h>
#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
#include <math.h>

[[cccc::comptime]]
Node *two(void) { return Quote("2"); }

// Higher than `*`, right associative.
[[cccc::operator("**.", infix, above("*"), right)]]
static int ipow(int a, int b) {
    int r = 1;
    while (b--)
        r *= a;
    return r;
}
// Between shift and relational, with <=>.
[[cccc::operator("<->", infix, above("<"), none)]]
static int sub_op(int a, int b) { return a - b; }
// Joining C levels.
[[cccc::operator("<+>", infix, same("+"))]]
static int add_op(int a, int b) { return a + b; }
// A new level between || and nothing looser.
[[cccc::operator("~~>", infix, below("||"))]]
// Between `+` and `*`, left associative.
[[cccc::operator("<~>", infix, 125, left)]]
static int times10(int a, int b) { return a * 10 + b; }
[[cccc::operator("!!!", postfix)]]
static int dbl(int a) { return a * 2; }
[[cccc::operator("%%", prefix)]]
static int neg(int a) { return -a; }
[[cccc::operator("<*>", infix, 130)]]
static double scale(double a, double b) { return a * b; }

struct Vec {
    int x, y;
};
[[cccc::operator("<+<", infix, same("<<"))]]
static struct Vec vec_add(struct Vec a, struct Vec b) {
    return (struct Vec){a.x + b.x, a.y + b.y};
}
// A repeat of the same definition is allowed.
[[cccc::operator("<+>", infix, same("+"))]]
static int add_op(int a, int b);

// A prototype binds, with the definition later.
[[cccc::operator("<.%", infix, same("+"))]]
static int forward_mod(int a, int b);
static int forward_mod(int a, int b) { return a % b; }

// A redeclaration binds an existing function.
static int existing(int a, int b) { return a * 100 + b; }
[[cccc::operator("<.<", infix, same("+"))]]
static int existing(int, int);

// Also a libm function.
[[cccc::operator("<^>", infix, above("*"), right)]]
double pow(double, double);

// The body of the definition sees its own operator.
[[cccc::operator("<!", prefix)]]
static int countdown(int n) { return n > 0 ? <!(n - 1) + 1 : 0; }

[[cccc::comptime(operator("<..>", infix, same("+")))]]
Node *make_pair_sum(Node *a, Node *b) {
    return Quote("$1 * 100 + $2", a, b);
}

[[cccc::comptime(operator("<|", prefix))]]
[[cccc::comptime(operator("|>", postfix))]]
Node *plus_one(Node *a) {
    return Quote("$1 + 1", a);
}

#pragma cccc comptime begin
[[cccc::operator("<&>", infix, same("+"))]]
static int block_op(int a, int b) { return a * 7 + b; }
#pragma cccc comptime end

[[cccc::comptime]]
Node *uses_block_op(void) {
    return MakeIntLiteral(3 <&> 1);
}

[[cccc::comptime]]
Node *in_quote(Node *a) {
    return Quote("($1 <+> 2) + ($1 <=> 0)", a);
}

[[cccc::comptime]]
Node *reflected(void) {
    Type *t = ^^Vec;
    Obj  *f = ^^ipow;
    int   s = (TypeSize(t) == 2 * sizeof(int)) + (f != 0) * 2;
    return MakeIntLiteral(s);
}

[[cccc::test]]
void new_levels_and_associativity(void) {
    AssertEq(2 **. 3 **. 2, 512);
    AssertEq(3 * 2 **. 2, 12);
    AssertEq(10 <-> 4 < 7, 1);
    AssertEq(1 << 3 <-> 2, 6);
}

[[cccc::test]]
void joining_a_c_level(void) {
    AssertEq(1 + 2 <+> 3 - 1, 5);
    AssertEq(2.0 <*> 3.0 * 2.0, 12.0);
    AssertEq(1 <<2 > 1, 1);
}

[[cccc::test]]
void below_or_and_user_levels(void) {
    AssertEq(0 || 1 ~~> 2, 12);
    AssertEq(1 ~~> 2 ~~> 3, 123);
    AssertEq(1 + 2 <~> 3 * 4, 1 + (2 * 10 + 12));
    AssertEq(1 ? 2 ~~> 1 : 0, 21);
    int x = 0;
    x     = 4 ~~> 2;
    AssertEq(x, 42);
}

[[cccc::test]]
void prefix_and_postfix(void) {
    int x = 5;
    AssertEq(x!!!, 10);
    AssertEq(x!!!!!!, 20);
    AssertEq(%%x, -5);
    AssertEq(%%x!!!, -10);
    AssertEq(%% %%x, 5);
    int a[2] = {3, 4};
    AssertEq(a[1]!!!, 8);
    AssertEq(sizeof(%%x), sizeof(int));
}

[[cccc::test]]
void struct_operands(void) {
    struct Vec v = (struct Vec){1, 2} <+< (struct Vec){3, 4};
    AssertEq(v.x * 10 + v.y, 46);
}

[[cccc::test]]
void comptime_callee(void) {
    AssertEq(4 <..> 2, 402);
    int x = 5;
    AssertEq(<|x, 6);
    AssertEq(x|>, 6);
}

[[cccc::test]]
void bound_by_declarations(void) {
    AssertEq(17 <.% 5, 2);
    AssertEq(3 <.< 4, 304);
    AssertEq(<!5, 5);
    AssertEq(2.0 <^> 3.0, 8.0);
}

[[cccc::test]]
void operator_in_a_comptime_block(void) {
    AssertEq(uses_block_op(), 22);
}

[[cccc::test]]
void threeway(void) {
    int    a = 1, b = 2;
    double d = 1.5;
    int    arr[2];
    AssertEq(a <=> b, -1);
    AssertEq(b <=> a, 1);
    AssertEq(a <=> a, 0);
    AssertEq(d <=> a, 1);
    AssertEq(&arr[1] <=> arr, 1);
    AssertEq(arr <=> &arr[0], 0);
    int i = 0;
    AssertEq(++i <=> 0, 1);
    AssertEq(i, 1);
    AssertEq(1 << 2 <=> 4, 0);
    int __a = 3, __b = 2;
    AssertEq(__b <=> __a, -1);
}

static constexpr int folded = 3 <=> 4;
static int threeway_global = 2.5 <=> 1.0;
enum { THREE = 3, FOUR = 4, ABOVE = FOUR <=> THREE };

[[cccc::test]]
void threeway_is_constant_for_constants(void) {
    static_assert((2 <=> 1) == 1);
    AssertEq(folded, -1);
    AssertEq(threeway_global, 1);
    AssertEq(two() <=> 1, 1);
    static_assert(ABOVE == 1);
    static_assert((sizeof(int) <=> 4) == 0);
    static_assert(((char)3 <=> -1) == 1);
    int two[(2 <=> 1) + 1];
    AssertEq(sizeof(two), 2 * sizeof(int));
    switch (1) {
        case 2 <=> 1:
            break;
        default:
            AssertFail();
    }
}

[[cccc::test]]
void reflect_operator(void) {
    AssertEq(reflected(), 3);
}

[[cccc::test]]
void quote_templates_see_operators(void) {
    AssertEq(in_quote(39), 42);
}
