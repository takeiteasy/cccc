// A static _BitInt fills its storage as a stored value does.
#include <stdatomic.h>
#include <string.h>
#include <cccc/reflection.h>
#include <cccc/testing.h>

typedef unsigned _BitInt(20)  u20;
typedef _BitInt(20)           s20;
typedef unsigned _BitInt(45)  u45;
typedef _BitInt(5)            s5;
typedef _BitInt(86)           s86;
typedef unsigned _BitInt(100) u100;

static u20  a = -1;
static s20  b = -7;
static u45  c = -1;
static s5   d = 19;
static s86  e = -5;
static u100 f = -1;
static struct { u20 x; s86 y; u20 z[2]; } g = {-1, -5, {-2, (1 << 20) + 3}};

@test void values(void) {
    AssertTrue(a == (u20)0xfffff);
    AssertEq((int)b, -7);
    AssertTrue(c >> 40 == 0x1f);
    AssertEq((int)d, -13);
    AssertTrue(e == -5);
    AssertTrue(e >> 80 == -1);
    AssertTrue(f >> 90 == 0x3ff);
    AssertTrue(g.x == a);
    AssertTrue(g.y < 0);
    AssertEq((int)g.z[1], 3);
}

@test void stored_bytes(void) {
    unsigned           w;
    unsigned long long q[2];
    signed char        s;
    memcpy(&w, &a, sizeof w);
    AssertEq(w, 0xfffff);
    memcpy(&w, &b, sizeof w);
    AssertTrue(w == -7u);
    memcpy(&s, &d, sizeof s);
    AssertEq(s, -13);
    s86 five = e;
    AssertEq(memcmp(&five, &e, sizeof e), 0);
    memcpy(q, &f, sizeof q);
    AssertTrue(q[0] == -1ull && q[1] == 0xfffffffff);
    memcpy(&w, &g.z[1], sizeof w);
    AssertEq(w, 3);
}

@test void atomics(void) {
    static _Atomic(u20) x = -1;
    u20 expected = -1;
    AssertTrue(atomic_compare_exchange_strong(&x, &expected, (u20)3));
    AssertTrue(x == 3);
}

@test void widest(void) {
    static _BitInt(64)            m = -0x7fffffffffffffff - 1;
    static unsigned _BitInt(64)   n = -1;
    static __int128               o = -1;
    static unsigned _BitInt(1)    p = 1;
    static _BitInt(65)            r = -1;
    AssertTrue(m < 0 && (unsigned long long)m == 1ull << 63);
    AssertTrue(n == -1ull);
    AssertTrue(o == -1);
    AssertTrue(p == 1);
    AssertTrue(r == -1);
}

// Bytes from a macro may have more bits than the type.
[[cccc::comptime]] void raw_global(void) {
    Obj *var = GlobalVar("raw", GetType("u20"));
    GlobalVarSetInitData(var, "\x45\x23\xf1\xff", 4);
}
raw_global();

@test void from_macro(void) {
    AssertTrue(raw == (u20)0x12345);
}
