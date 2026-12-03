// CCCC_FLAGS: --testing
// User-defined operators, `^^` and `<=>`.

static int ipow(int a, int b) {
    int r = 1;
    while (b--)
        r *= a;
    return r;
}
static int sub_op(int a, int b) { return a - b; }
static int add_op(int a, int b) { return a + b; }
static int times10(int a, int b) { return a * 10 + b; }
static int dbl(int a) { return a * 2; }
static int neg(int a) { return -a; }
static double scale(double a, double b) { return a * b; }

struct Vec {
    int x, y;
};
static struct Vec vec_add(struct Vec a, struct Vec b) {
    return (struct Vec){a.x + b.x, a.y + b.y};
}

// Higher than `*`, right associative.
[[cccc::operator("**.", infix, above("*"), right, ipow)]];
// Between shift and relational, with <=>.
[[cccc::operator("<->", infix, above("<"), none, sub_op)]];
// Joining C levels.
[[cccc::operator("<+>", infix, same("+"), add_op)]];
[[cccc::operator("<*>", infix, 130, scale)]];
// A new level between || and nothing looser.
[[cccc::operator("~~>", infix, below("||"), times10)]];
// Between `+` and `*`, left associative.
[[cccc::operator("<~>", infix, 125, left, times10)]];
[[cccc::operator("!!!", postfix, dbl)]];
[[cccc::operator("%%", prefix, neg)]];
[[cccc::operator("<+<", infix, same("<<"), vec_add)]];
// A repeat of the same definition is allowed.
[[cccc::operator("<+>", infix, same("+"), add_op)]];
[[cccc::operator("<=>", infix, above("<"), none, __cccc_compare)]];

[[cccc::comptime]]
Node *make_pair_sum(Node *a, Node *b) {
    return Quote("$1 * 100 + $2", a, b);
}
[[cccc::operator("<..>", infix, same("+"), make_pair_sum)]];

[[cccc::comptime]]
Node *in_quote(Node *a) {
    return Quote("($1 <+> 2) + ($1 <=> 0)", a);
}

[[cccc::comptime]]
Node *reflected(void) {
    Type *t = ^^Vec;
    Obj  *f = ^^ipow;
    int   s = (TypeSize(t) == 2 * sizeof(int)) + (f != 0) * 2 +
            ((1 <=> 2) == -1) * 4;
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
}

static constexpr int folded = 3 <=> 4;

[[cccc::test]]
void threeway_is_constant_for_constants(void) {
    static_assert((2 <=> 1) == 1);
    AssertEq(folded, -1);
    AssertEq(__cccc_compare(4, 4), 0);
}

[[cccc::test]]
void reflect_operator(void) {
    AssertEq(reflected(), 7);
}

[[cccc::test]]
void quote_templates_see_operators(void) {
    AssertEq(in_quote(39), 42);
}
