// CCCC_FLAGS: --testing

// An expression holding a comptime call takes its type from what the call
// expands to.

#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
#include <math.h>
#include <stdarg.h>

struct ct_pair {
    int x, y;
};

double         ct_array[3] = {1.5, 2.5, 3.5};
struct ct_pair ct_pairs[2] = {{1, 2}, {3, 4}};
float          ct_float    = 2.5f;

[[cccc::comptime]] Node *half(void) { return MakeFloatLiteral(2.5); }
[[cccc::comptime]] Node *two(void) { return MakeIntLiteral(2); }
[[cccc::comptime]] Node *arr(void) { return Quote("ct_array"); }
[[cccc::comptime]] Node *pairs(void) { return Quote("ct_pairs"); }
[[cccc::comptime]] Node *pair(void) { return Quote("ct_pairs[1]"); }
[[cccc::comptime]] Node *fl(void) { return Quote("ct_float"); }

double ct_global = half() + 1;
int    ct_sized[(two() + 1) * 2];

[[cccc::test]] void arithmetic(void) {
    double b = half() + 1;
    AssertEq(b == 3.5, 1);
    AssertEq(half() - 1 == 1.5, 1);
    AssertEq(1 + half() * 2 == 6.0, 1);
    AssertEq(half() / 2 == 1.25, 1);
    AssertEq(-half() == -2.5, 1);
    AssertEq(+half() == 2.5, 1);
    AssertEq((half() + half()) * 2 == 10.0, 1);
    AssertEq(sizeof(char[two() + 1]), 3);
    AssertEq((two() << 3) + (two() % 2) + (~two() & 7), 21);
}

[[cccc::test]] void comparison_and_conditional(void) {
    int yes = 1;
    AssertEq(half() < 3, 1);
    AssertEq(half() > 2, 1);
    AssertEq(half() == 2, 0);
    AssertEq((yes ? half() : 1) == 2.5, 1);
    AssertEq((yes ? 1 : half()) == 1.0, 1);
    AssertEq(!half(), 0);
    AssertEq(({ half(); }) + 1 == 3.5, 1);
}

[[cccc::test]] void pointers_and_members(void) {
    AssertEq(arr()[1] == 2.5, 1);
    AssertEq(*(arr() + 2) == 3.5, 1);
    AssertEq(*arr() == 1.5, 1);
    AssertEq((arr() + 2) - arr(), 2);
    AssertEq(1 [arr()] == 2.5, 1);
    AssertEq(pair().y, 4);
    AssertEq(pairs()[1].x, 3);
    AssertEq((pairs() + 1)->y, 4);
    AssertEq(pairs()->y, 2);
    AssertEq(*&arr()[2] == 3.5, 1);
}

[[cccc::test]] void stores(void) {
    arr()[0] = 7;
    AssertEq(ct_array[0] == 7.0, 1);
    *arr() = 1.5;
    AssertEq(ct_array[0] == 1.5, 1);
    pairs()[0].x = 9;
    AssertEq(ct_pairs[0].x, 9);
    pairs()[0].x = 1;
}

int ct_take(int n, ...) {
    va_list ap;
    va_start(ap, n);
    double sum = 0;
    for (int i = 0; i < n; i++)
        sum += va_arg(ap, double);
    va_end(ap);
    return (int)(sum * 2);
}

[[cccc::test]] void variadic_promotion(void) {
    AssertEq(ct_take(1, fl()), 5);
    AssertEq(ct_take(2, half(), fl() + 0), 10);
}

[[cccc::test]] void static_storage(void) {
    AssertEq(ct_global == 3.5, 1);
    AssertEq(sizeof ct_sized / sizeof ct_sized[0], 6);
}

double ct_double = 2.75;
int    ct_global_finite = isfinite(half());
int    ct_sized_finite[isfinite(half()) + 1];
int    ct_int_double(double d) { return (int)d; }
struct ct_pair ct_sum(struct ct_pair p) { return p; }
struct ct_pair ct_return_pair(void) { return pair(); }
int ct_return_narrowed(void) { return half(); }

[[cccc::test]] void converted_after_expansion(void) {
    int i = half();
    AssertEq(i, 2);
    i = half();
    AssertEq(i, 2);
    AssertEq((int)half(), 2);
    AssertEq(ct_return_narrowed(), 2);
    AssertEq(ct_int_double(two()), 2);
    struct ct_pair a = pair(), b, c[2] = {pair(), pair()};
    b = pair();
    struct ct_pair d = (struct ct_pair)pair();
    AssertEq(a.y + b.y + c[1].y + d.y, 16);
    AssertEq(ct_return_pair().x, 3);
    AssertEq(ct_sum(pair()).y, 4);
}

[[cccc::test]] void range_initializer(void) {
    int a[4] = {[0 ... 3] = half()};
    AssertEq(a[0] + a[3], 4);
}

[[cccc::test]] void classification(void) {
    AssertEq(isnan(half()) || isinf(half()) || signbit(half()), 0);
    AssertEq(isfinite(half()) && isnormal(fl()), 1);
    AssertEq(fpclassify(half()), FP_NORMAL);
    AssertEq(fpclassify(fl()), FP_NORMAL);
    AssertEq(isnan(arr()[0]) + isinf(fl() * 2), 0);
    AssertEq(__builtin_fpclassify(10, 11, 12, 13, 14, fl() - fl()), 14);
    AssertEq(isnan(two()) + isinf(two() + 1), 0);
    AssertEq(ct_global_finite, 1);
    AssertEq(sizeof ct_sized_finite / sizeof ct_sized_finite[0], 2);
}

// A comptime call inside a static array, struct or union initializer.

[[cccc::comptime]] Node *seven(void) { return MakeIntLiteral(7); }

struct ct_box {
    int a[2];
    struct ct_pair in;
};
union ct_slot {
    int  i;
    char c;
};

static int            ct_static_array[2]  = {seven(), 1};
static int            ct_inferred[]       = {1, seven(), 2};
static int            ct_designated[4]    = {[1] = seven(), [3] = two()};
static int            ct_range[4]         = {[0 ... 3] = seven()};
static struct ct_pair ct_static_struct    = {seven(), 1};
static struct ct_box  ct_box              = {{seven(), two()}, {two(), seven()}};
static union ct_slot  ct_union            = {seven()};
static struct ct_pair ct_static_pairs[2]  = {{seven(), 1}, {2, two()}};

[[cccc::test]] void static_aggregates(void) {
    AssertEq(ct_static_array[0], 7);
    AssertEq(ct_static_array[1], 1);
    AssertEq(sizeof ct_inferred / sizeof ct_inferred[0], 3);
    AssertEq(ct_inferred[1], 7);
    AssertEq(ct_inferred[2], 2);
    AssertEq(ct_designated[0], 0);
    AssertEq(ct_designated[1], 7);
    AssertEq(ct_designated[3], 2);
    AssertEq(ct_range[0] + ct_range[3], 14);
    AssertEq(ct_static_struct.x, 7);
    AssertEq(ct_static_struct.y, 1);
    AssertEq(ct_box.a[0] + ct_box.a[1] + ct_box.in.x + ct_box.in.y, 18);
    AssertEq(ct_union.i, 7);
    AssertEq(ct_static_pairs[0].x + ct_static_pairs[1].y, 9);
}

[[cccc::test]] void static_local_aggregates(void) {
    static int            arr[2] = {seven(), 1};
    static struct ct_pair p      = {two(), seven()};
    AssertEq(arr[0], 7);
    AssertEq(p.x + p.y, 9);
}
