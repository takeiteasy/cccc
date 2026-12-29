// @compare.
#include <cccc/derive/compare.h>
#include <cccc/methods.h>
#include <cccc/testing.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>

#define BELOW(a, b)                                                            \
    AssertTrue((a) < (b));                                                     \
    AssertTrue((b) > (a));                                                     \
    AssertTrue((a) <= (b));                                                    \
    AssertFalse((a) >= (b));                                                   \
    AssertTrue(((a) <=> (b)) < 0 && ((b) <=> (a)) > 0)
#define LEVEL(a, b)                                                            \
    AssertTrue(((a) <=> (b)) == 0 && ((b) <=> (a)) == 0);                      \
    AssertTrue((a) <= (b) && (a) >= (b));                                      \
    AssertFalse((a) < (b) || (a) > (b))

typedef enum { LOW = -1, HIGH = 1 } Level;

@ordered
typedef struct {
    int                i;
    unsigned long long u;
    int                bits : 3;
    Level              level;
    __int128           wide;
    char               name[4];
    int                grid[2][2];
    struct { int p; };
} Values;

@test void members_in_order(void) {
    Values a = {0}, b = {0};
    LEVEL(a, b);
    AssertTrue(a == b);
    AssertEq(Values_compare(&a, &b), 0);
    AssertEq(a.compare(&b), 0);
#define ORDERS(member, low, high)                                              \
    a.member = low;                                                            \
    b.member = high;                                                           \
    BELOW(a, b);                                                               \
    AssertTrue(a != b)
    // Each decides although the later ones say the opposite.
    ORDERS(p, 1, 2);
    ORDERS(grid[1][1], 3, 2 + 2);
    ORDERS(grid[0][1], 1, 2);
    ORDERS(name[1], 0, 'a');
    ORDERS(wide, -((__int128)1 << 100), (__int128)1 << 100);
    ORDERS(level, LOW, HIGH);
    ORDERS(bits, -1, 1);
    ORDERS(u, 1, ULLONG_MAX);
    ORDERS(i, INT_MIN, INT_MAX); // a subtraction would overflow
    b.i = INT_MIN;
    b.u = 0;
    BELOW(b, a);
}

@compare
typedef struct { char s[4]; } Text;

@test void strings_by_unsigned_bytes(void) {
    Text a = {"a"}, b = {"b"}, ab = {"ab"}, high = {"\xff"}, junk = {{'a', 0, 'z'}};
    BELOW(a, b);
    BELOW(a, ab);
    BELOW(ab, b);
    BELOW(b, high);
    LEVEL(a, junk);
}

@compare
typedef struct { double d; } Real;

static int by_real(const void *a, const void *b) { return Real_compare(a, b); }

@test void nan_sorts_last(void) {
    Real one = {1}, nan = {NAN}, minus = {-0.0}, plus = {0.0};
    BELOW(one, nan);
    LEVEL(nan, nan);
    LEVEL(minus, plus);
    Real list[] = {{NAN}, {3}, {-INFINITY}, {NAN}, {1}, {INFINITY}};
    qsort(list, 6, sizeof *list, by_real);
    AssertTrue(list[0].d == -INFINITY && list[1].d == 1 && list[2].d == 3 &&
               list[3].d == INFINITY && isnan(list[4].d) && isnan(list[5].d));
}

@compare
typedef struct {
    int plain;
    int second @compare_order(2);
    int down @compare_order(-1) @compare_desc;
    int also_second @compare_order(2);
    int skipped @skip("equals");
} Ranked;

@test void chosen_order(void) {
    BELOW(((Ranked){9, 9, 2, 9}), ((Ranked){0, 0, 1, 0}));
    BELOW(((Ranked){9, 1, 1, 9}), ((Ranked){0, 2, 1, 0}));
    BELOW(((Ranked){9, 1, 1, 1}), ((Ranked){0, 1, 1, 2}));
    BELOW(((Ranked){1, 1, 1, 1}), ((Ranked){2, 1, 1, 1}));
    LEVEL(((Ranked){1, 1, 1, 1, 5}), ((Ranked){1, 1, 1, 1, 6}));
}

typedef struct { int v; } Digit;
@operator("==")
bool digit_equals(Digit a, Digit b) { return a.v % 10 == b.v % 10; }
@operator("<=>")
int digit_compare(const Digit *a, const Digit *b) { return a->v % 10 - b->v % 10; }

@compare
typedef struct Item {
    const char   *name @content @compare_desc;
    int          *v @owned(n);
    int           n @skip("equals");
    const char   *raw @content(size);
    unsigned long size @skip("equals");
    Digit         digit;
    struct Item  *next @owned;
} Item;

@test void what_pointers_lead_to(void) {
    int  v1[] = {1, 2, 3}, v2[] = {1, 2, 4};
    char n1[] = "a", n2[] = "a";
    Item a = {n1, v1, 3, "x\0a", 3, {3}}, b = {n2, v1, 3, "x\0a", 3, {13}};
    LEVEL(a, b);
    n2[0] = 'b';
    BELOW(b, a);
    n2[0] = 'a';
    b.v = v2;
    BELOW(a, b);
    b.n = 2;
    BELOW(b, a); // a prefix, so the shorter one
    b.v = v1;
    BELOW(b, a); // the same array, but fewer of it
    b.v = 0;
    BELOW(b, a); // NULL is first
    b.v = v1;
    b.n = 3;
    b.raw = "x\0b";
    BELOW(a, b);
    b.raw   = a.raw;
    b.digit = (Digit){24};
    BELOW(a, b);
    b.digit = a.digit;
    b.next  = &a;
    BELOW(a, b);
}

typedef struct Late Late;
@compare
typedef struct { Late *late @content; } Early;
@compare
struct Late { int v; };

@test void forward_declared(void) {
    Late  one = {1}, two = {2};
    Early a = {&one}, b = {&two};
    BELOW(a, b);
}
