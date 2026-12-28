// An `int` or `double` that a call returns, converted to a multi-word integer.
#include <cccc/testing.h>

typedef __int128 Wide;
typedef struct { int n; Wide w[2]; } S;

static int       small(int n) { return n; }
static unsigned  positive(unsigned n) { return n; }
static double    real(double d) { return d; }
static Wide      wide(Wide w) { return w; }
static bool      truth(int n) { return n; }
static char     *nowhere(void) { return 0; }
static Wide      sum(Wide a, int b, Wide c, _BitInt(100) d) { return a + b * c + d; }

static Wide global[2];

@test void stored(void) {
    static S s;
    Wide     local = small(-3);
    global[1]      = small(5);
    s.w[1]         = positive(4000000000u);
    AssertTrue(local == -3);
    AssertTrue(global[1] == 5 && global[0] == 0);
    AssertTrue(s.w[1] == 4000000000u && s.w[0] == 0 && s.n == 0);
    for (int i = 0; i < 2; i++)
        s.w[i] = (int)positive(3 + i) - 4;
    AssertTrue(s.w[0] == -1 && s.w[1] == 0);
    s.w[small(1)] = small(2) + small(3) * small(4);
    AssertTrue(s.w[1] == 14);
    s.w[1] += small(6);
    s.w[1] -= wide(small(1));
    AssertTrue(s.w[1] == 19);
}

@test void in_expressions(void) {
    Wide one = 1;
    AssertTrue((one << 100) + small(1) == ((one << 100) | small(1)));
    AssertTrue(small(2) * (one << 70) == one << small(71));
    AssertTrue((truth(3) ? (Wide)small(8) : wide(9)) == 8);
    AssertTrue((small(0) ? wide(8) : small(9)) == 9);
    AssertTrue(sum(small(1), small(2), small(3), small(4)) == 11);
    AssertTrue(sum(wide(small(1)), small(2), wide(small(3)), (_BitInt(100))real(4)) == 11);
    AssertTrue((Wide)real(-2.5) == -2);
    AssertTrue((Wide)truth(7) == 1);
    AssertTrue((Wide)(unsigned long)nowhere() == 0);
    AssertTrue((_BitInt(90))small(-1) == -1);
    AssertTrue((unsigned _BitInt(90))small(-1) == ((unsigned _BitInt(90))1 << 89) * 2 - 1);
    AssertTrue((small(1), (Wide)small(2)) == 2);
}

static Wide returned(int n) { return small(n); }

@test void in_a_return(void) {
    AssertTrue(returned(-9) == -9);
    AssertTrue(returned(small(9)) + returned(1) == 10);
}
