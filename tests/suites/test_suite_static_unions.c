// A static union keeps every byte of its initializer, whichever member it named.
#include <string.h>
#include <cccc/reflection.h>
#include <cccc/testing.h>

union Padded { unsigned word; struct { char c; int i; } s; };
union Bits { struct { unsigned x : 3; unsigned : 5; unsigned y : 9; } b; unsigned word; };
union Single { float f; unsigned word; };
union Real { double d; unsigned long long word; };
union Pointer { struct { char c; int *p; } s; unsigned long long words[2]; };
union Nested {
    union { unsigned word; struct { char c; short s; } b; } in;
    struct { char x; int y; } out;
};
struct Anonymous { int k; union { unsigned word; struct { char c; int i; }; }; };
union Exact { unsigned _BitInt(20) q; unsigned word; };
union Wide { unsigned long long words[2]; _BitInt(86) q; };

@test void padding(void) {
    static union Padded       a = {0x12345678};
    static const union Padded b[2] = {{0xabcdef01}, {.s = {1, 2}}};
    volatile int i = 1;
    AssertTrue(a.word == 0x12345678);
    AssertTrue(b[i - 1].word == 0xabcdef01);
    AssertEq(b[i].s.i, 2);
}

@test void bit_fields(void) {
    static union Bits a = {.word = 0xffffffff}, b = {{5, 300}};
    AssertTrue(a.word == 0xffffffff);
    AssertEq(b.b.x, 5);
    AssertEq(b.b.y, 300);
}

@test void not_a_number(void) {
    static union Single a = {.word = 0x7f800001}, b = {.word = 0xffc00000};
    static union Real   c = {.word = 0xfff0000000000123}, d = {.d = 1.5};
    AssertTrue(a.word == 0x7f800001);
    AssertTrue(b.word == 0xffc00000);
    AssertTrue(c.word == 0xfff0000000000123);
    AssertTrue(d.d == 1.5);
}

static int target;

@test void pointers(void) {
    static union Pointer a = {.words = {0x1122334455667788, 7}};
    static union Pointer b = {.s = {3, &target}};
    static union { char *p; struct { char c; short s; } b; } c[] = {
        {.p = "hi"}, {.b = {1, 2}}};
    static union { struct { char c; int i; } s; int *p; } d = {.p = &target};
    AssertTrue(a.words[0] == 0x1122334455667788);
    AssertTrue(a.words[1] == 7);
    AssertTrue(b.s.p == &target);
    AssertEq(strcmp(c[0].p, "hi"), 0);
    AssertEq(c[1].b.s, 2);
    AssertTrue(d.p == &target);
}

@test void nested(void) {
    static union Nested     a = {.in.word = 0xdeadbeef}, b = {.out = {1, -2}};
    static struct Anonymous c[] = {{1, {0xabcdef01}}, {2, {.c = 5, .i = 9}}};
    static union Padded     d = (union Padded){0x87654321};
    AssertTrue(a.in.word == 0xdeadbeef);
    AssertEq(b.out.y, -2);
    AssertTrue(c[0].word == 0xabcdef01);
    AssertEq(c[1].c, 5);
    AssertEq(c[1].i, 9);
    AssertTrue(d.word == 0x87654321);
}

@test void bit_ints(void) {
    static union Exact a = {.word = 0xfff12345}, b = {-1};
    static union Wide  c = {.q = -5}, d = {{1, 0x3fffff}};
    AssertTrue(a.word == 0xfff12345);
    AssertTrue(b.q == (unsigned _BitInt(20))0xfffff);
    AssertTrue(c.q == -5);
    AssertTrue(d.words[1] == 0x3fffff);
}

@test void small_members(void) {
    static union { _Bool b; unsigned char c; } a = {.c = 200};
    static union { struct {} none; unsigned word; } b = {.word = 0xabcdef12};
    static union { long double l; unsigned char c[sizeof(long double)]; }
        c = {.c = {1, 2, 3}}, d = {1.5L};
    AssertEq(a.c, 200);
    AssertTrue(b.word == 0xabcdef12);
    AssertEq(c.c[1], 2);
    AssertEq(c.c[2], 3);
    AssertTrue(d.l == 1.5L);
}

// The bytes come from a macro, so no member is named.
[[cccc::comptime]] void raw_union(void) {
    Obj *var = GlobalVar("raw", GetType("union Padded"));
    GlobalVarSetInitData(var, "\x01\x02\x03\x04\0\0\0\0", 8);
}
raw_union();

[[cccc::comptime]] void raw_nan(void) {
    Obj *var = GlobalVar("raw_float", GetType("union Single"));
    GlobalVarSetInitData(var, "\x01\0\x80\x7f", 4);
}
raw_nan();

@test void from_macro(void) {
    AssertTrue(raw.word == 0x04030201);
    AssertTrue(raw_float.word == 0x7f800001);
}

// A comptime variable reaches the program as a copy of its bytes.
[[cccc::comptime]] union Padded make_union(void) {
    union Padded u;
    u.word = 0x12345678;
    return u;
}
[[cccc::comptime]] union Padded computed = make_union();
[[cccc::comptime]] Node *computed_ptr(void) { return GetComptimePtr("computed"); }

@test void from_comptime(void) {
    union Padded *p = computed_ptr();
    AssertTrue(p->word == 0x12345678);
    AssertEq(p->s.i, 0);
}

// The host takes the bits above a _BitInt's width from its sign.
static union { unsigned x : 30; _BitInt(17) a; } sign  = {.a = -3};
static union { unsigned x : 30; _BitInt(17) a; } plain = {.x = 0x3ffffffd};
static union { unsigned char x[5]; _BitInt(33) a; } bytes = {.a = -3};
static union { unsigned x : 20; unsigned _BitInt(17) a; } none = {.a = 0x1fffd};
static union { unsigned x : 7; _BitInt(5) a; _BitInt(6) z; } many[2] = {
    {.a = -3}, {.z = -3}};
static struct {
    char tag;
    union { unsigned x : 30; _BitInt(17) a[1]; struct { _BitInt(17) a; } s; } u;
} deep[2] = {{1, {.a = {-3}}}, {2, {.s = {-4}}}};

@test void sign_of_bitint(void) {
    AssertEq((int)sign.a, -3);
    AssertEq(plain.x, 0x3ffffffd);
    AssertEq((long long)bytes.a, -3);
    AssertEq((unsigned)none.a, 0x1fffd);
    AssertEq((int)many[0].a, -3);
    AssertEq((int)many[1].z, -3);
    AssertEq((int)deep[0].u.a[0], -3);
    AssertEq((int)deep[1].u.s.a, -4);
}
