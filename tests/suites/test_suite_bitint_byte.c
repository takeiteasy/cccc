// _BitInt(8) and _BitInt(16) are not promoted to int, as char and short are.
// CCCC_SAFETY_OFF: overflow -- wraps signed values on purpose
#include <cccc/testing.h>

typedef unsigned _BitInt(8)  u8;
typedef _BitInt(8)           s8;
typedef unsigned _BitInt(16) u16;
typedef _BitInt(16)          s16;
typedef unsigned _BitInt(5)  u5;

@test void wraps(void) {
    volatile u8  a = 1, k = 200;
    volatile u16 h = 1;
    AssertEq((int)-a, 255);
    AssertEq((int)~a, 254);
    AssertEq((int)(k + k), 144);
    AssertEq((int)(a - k), 57);
    AssertEq((int)(k * k), 64);
    AssertEq((int)((a << 7) << 1), 0);
    AssertEq((int)-h, 65535);
}

@test void wraps_signed(void) {
    volatile s8  m = -128, n = 100;
    volatile s16 q = -32768;
    AssertEq((int)(n + n), -56);
    AssertEq((int)-m, -128);
    AssertEq((int)(m / (s8)-1), -128);
    AssertEq((int)(q - (s16)1), 32767);
}

@test void used_unconverted(void) {
    volatile u8 k = 200, h = 128;
    AssertEq((int)((k + k) >> 1), 72);
    AssertEq((int)((k + k) / (u8)3), 48);
    AssertEq((int)((k + k) % (u8)7), 4);
    AssertTrue(k + k < k);
    AssertTrue(!(h + h));
    AssertTrue((double)(k + k) == 144);
    AssertEq((int)((u16)k + k), 400);
    AssertEq((int)(u16)(k + k), 144);
    AssertEq((k + k) + 1000, 1144);
    int hits[400] = {[144] = 7};
    AssertEq(hits[(int)(k + k)], 7);
}

@test void branches(void) {
    volatile u8 k = 200, h = 128;
    int taken = 0;
    if (h + h)
        taken |= 1;
    while (h + h) {
        taken |= 2;
        break;
    }
    taken |= h + h ? 4 : 0;
    taken |= (h + h && 1) ? 8 : 0;
    AssertEq(taken, 0);
    switch (k + k) {
        case 144: taken = 1; break;
    }
    AssertEq(taken, 1);
}

@test void products(void) {
    volatile u16 w = 60000, v = 7;
    AssertEq((int)((w * w) >> 3), 5248);
    AssertEq((int)(w % v * w), 3 * 60000 % 65536);
    AssertEq((int)((w + w) * w), (int)(2u * 60000 * 60000 % 65536));
}

@test void updates(void) {
    u8 a = 250;
    a += 10;
    AssertEq((int)a, 4);
    a -= 5;
    AssertEq((int)a--, 255);
    a = 255;
    AssertEq((int)++a, 0);
    u8 v[2] = {250, 9};
    v[0] += 10;
    AssertEq((int)v[0], 4);
    AssertEq((int)v[1], 9);
    struct { u8 f : 7; u8 g; } s = {100, 255};
    AssertEq((int)-s.f, 156);
    s.g++;
    AssertEq((int)s.g, 0);
}

static int calls;
static u5  narrow(u5 x) { calls++; return x; }
static u8  byte(u8 x) { calls++; return x; }
static u16 word(u16 x) { calls++; return x; }

@test void operands_with_effects(void) {
    calls = 0;
    AssertEq((int)(narrow(30) + narrow(30)), 28);
    AssertEq((int)(byte(200) + byte(200)), 144);
    AssertEq((int)(byte(200) * byte(200)), 64);
    AssertEq((int)(word(60000) * word(60000)), 41984);
    AssertEq(calls, 8);
}
