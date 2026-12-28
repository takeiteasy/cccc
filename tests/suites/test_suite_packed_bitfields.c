// CCCC_FLAGS: --testing
#include <cccc/reflection.h>
#include <cccc/testing.h>
#include <stdlib.h>
#include <string.h>

// Suite: bit-fields of packed and `#pragma pack` structs. Sizes and bytes are
// those of clang and gcc.

#define PACKED __attribute__((packed))

struct PACKED Cross { int a : 3; int b : 30; int c : 5; };
struct PACKED Two { char c; int a : 5; };
struct PACKED Nine { unsigned a : 3; long long b : 64; };
struct PACKED Split { char c; int a : 3; int : 0; int b : 3; };
struct PACKED Raised { char c; int a : 5; int b : 30 __attribute__((aligned(4))); };
struct One { short s; int a : 20 PACKED; int b : 20 PACKED; };
struct PACKED Mixed { _Bool f : 1; enum Color { RED, BLUE = 5 } e : 7; char c; unsigned short h : 13; };
#pragma pack(push, 1)
struct Pragma1 { int a : 3; int b : 30; int c : 5; };
#pragma pack(pop)
#pragma pack(push, 2)
struct Pragma2 { int a : 3; int b : 30; int c : 5; };
struct Capped { char c; int a : 5 __attribute__((aligned(16))); };
#pragma pack(pop)
#pragma pack(push, 4)
struct Pragma4 { short s; int a : 20; long long b : 50; int d : 3; };
struct __attribute__((aligned(16))) Outer { long long a : 40; char c; };
#pragma pack(pop)
#pragma pack(push, 16)
struct Pragma16 { int a : 3; int b : 30; int c : 5; };
#pragma pack(pop)
typedef int low_int __attribute__((aligned(1)));
struct Lowered { char c; low_int a : 20; low_int b : 20; };
union PACKED Union { char c; int x : 20; };
struct PACKED Wide { unsigned a : 3; _BitInt(100) w : 90; unsigned c : 3; };

[[cccc::test]] void test_layout(void) {
    AssertEq(sizeof(struct Cross), 5);
    AssertEq(sizeof(struct Two), 2);
    AssertEq(sizeof(struct Nine), 9);
#if defined(__aarch64__) && !defined(__APPLE__)
    AssertEq(sizeof(struct Split), 8); // `int : 0` aligns the struct
#else
    AssertEq(sizeof(struct Split), 5);
#endif
    AssertEq(sizeof(struct Raised), 8);
    AssertEq(sizeof(struct One), 8);
    AssertEq(_Alignof(struct One), 2);
    AssertEq(sizeof(struct Mixed), 4);
    AssertEq(sizeof(struct Pragma1), 5);
    AssertEq(sizeof(struct Pragma2), 6);
    AssertEq(_Alignof(struct Pragma2), 2);
    AssertEq(_Alignof(struct Capped), 2);
    AssertEq(sizeof(struct Pragma4), 12);
    AssertEq(sizeof(struct Outer), 16);
    AssertEq(_Alignof(struct Outer), 16);
    AssertEq(sizeof(struct Pragma16), 8);
    AssertEq(sizeof(struct Lowered), 6);
    AssertEq(sizeof(union Union), 3);
    AssertEq(sizeof(struct Wide), 12);
}

static struct Cross cross = {.a = -1, .b = 0x12345678, .c = -3};
static union Union  un    = {.x = -1};
static struct Wide  wide  = {.a = 5, .w = -2, .c = 6};
static union { char c; int x : 9; unsigned y : 30; } low = {.x = -1}, high = {.y = 0x2fffffff};
static union { _Bool b; unsigned x : 4; } narrow = {.x = 5};
static union { unsigned x : 30; _BitInt(17) a; } bits = {.x = 0x2fffffff};
static struct { union Union u; char after; } in_union = {{.x = -1}, 7};

[[cccc::test]] void test_bytes(void) {
    struct Cross s = {.a = -1, .b = 0x12345678, .c = -3};
    Assert(!memcmp(&s, "\xc7\xb3\xa2\x91\x3a", 5));
    Assert(!memcmp(&cross, "\xc7\xb3\xa2\x91\x3a", 5));
    Assert(!memcmp(&un, "\xff\xff\x0f", 3));
    AssertEq(un.x, -1);
    AssertEq(in_union.after, 7);
    AssertEq(low.x, -1);
    AssertEq(high.y, 0x2fffffff);
    AssertEq(narrow.x, 5);
    AssertEq(bits.x, 0x2fffffff);
    AssertEq(wide.a, 5);
    Assert(wide.w == -2);
    AssertEq(wide.c, 6);
}

// Every width at every bit of a byte, between neighbours that must survive.
#define FIELD(o, w)                                                            \
    do {                                                                       \
        struct PACKED { unsigned p : o; long long f : w; unsigned q : 5; } s;  \
        struct PACKED { unsigned p : o; unsigned long long f : w; unsigned q : 5; } u; \
        const unsigned long long bits = 0x9e3779b97f4a7c15ULL;                 \
        const unsigned long long mask = ~0ULL >> (64 - (w));                   \
        AssertEq(sizeof s, (o + (w) + 5 + 7) / 8);                             \
        memset(&s, 0xff, sizeof s);                                            \
        memset(&u, 0, sizeof u);                                               \
        s.f = (long long)bits;                                                 \
        u.f = bits;                                                            \
        Assert(s.f == (long long)(bits << (64 - (w))) >> (64 - (w)));          \
        Assert(u.f == (bits & mask));                                          \
        Assert(s.p == (1u << o) - 1 && s.q == 31 && !u.p && !u.q);             \
        s.f = 0;                                                               \
        u.f--;                                                                 \
        u.f += 2;                                                              \
        Assert(!s.f && s.q == 31 && u.f == ((bits + 1) & mask));               \
    } while (0)
#define FIELDS8(o, w)                                                          \
    FIELD(o, w + 1); FIELD(o, w + 2); FIELD(o, w + 3); FIELD(o, w + 4);        \
    FIELD(o, w + 5); FIELD(o, w + 6); FIELD(o, w + 7); FIELD(o, w + 8)
#define FIELDS(o)                                                              \
    FIELDS8(o, 0); FIELDS8(o, 8); FIELDS8(o, 16); FIELDS8(o, 24);              \
    FIELDS8(o, 32); FIELDS8(o, 40); FIELDS8(o, 48); FIELDS8(o, 56)

[[cccc::test]] void test_every_width_at_bit_1(void) { FIELDS(1); }
[[cccc::test]] void test_every_width_at_bit_2(void) { FIELDS(2); }
[[cccc::test]] void test_every_width_at_bit_3(void) { FIELDS(3); }
[[cccc::test]] void test_every_width_at_bit_4(void) { FIELDS(4); }
[[cccc::test]] void test_every_width_at_bit_5(void) { FIELDS(5); }
[[cccc::test]] void test_every_width_at_bit_6(void) { FIELDS(6); }
[[cccc::test]] void test_every_width_at_bit_7(void) { FIELDS(7); }
[[cccc::test]] void test_every_width_at_bit_0(void) { FIELDS(8); }

static int twice(int x) { return 2 * x; }

[[cccc::test]] void test_through_a_pointer(void) {
    struct Pragma4 *p = malloc(sizeof *p);
    p->s = 1;
    p->a = -99;
    p->b = -(1LL << 48);
    p->d = 2;
    p->a = twice(p->a) + twice((int)(p->b >> 48));
    AssertEq(p->a, -200);
    AssertEq(p->b, -(1LL << 48));
    AssertEq(p->d, 2);
    AssertEq(p->s, 1);
    free(p);
}

// Only the field's own bytes are touched, so this passes the bounds check too.
[[cccc::test]] void test_no_byte_past_the_struct(void) {
    unsigned char bytes[3] = {0, 0, 0xaa};
    struct Two   *p        = (struct Two *)bytes;
    p->a                   = -7;
    AssertEq(p->a, -7);
    AssertEq(bytes[2], 0xaa);
    struct Two *heap = malloc(sizeof *heap);
    heap->a          = 9;
    AssertEq(heap->a, 9);
    free(heap);
}

[[cccc::test]] void test_kinds(void) {
    struct Mixed m = {1, BLUE, 'x', 0x1fff};
    m.h++;
    m.e = RED;
    AssertEq(m.f, 1);
    AssertEq(m.e, RED);
    AssertEq(m.c, 'x');
    AssertEq(m.h, 0);
    struct Lowered l = {1, -5, 77};
    l.a *= 3;
    AssertEq(l.a, -15);
    AssertEq(l.b, 77);
}

// The container of an ordinary _BitInt bit-field is stored whole.
[[cccc::test]] void test_bitint_keeps_its_neighbour(void) {
    struct { unsigned _BitInt(17) a : 10; unsigned b : 20; } s = {0, 0xfffff};
    s.a = 3;
    AssertEq(s.b, 0xfffff);
}

[[cccc::test]] struct Cross returns_a_struct(void) {
    return (struct Cross){.a = 1, .b = -9, .c = 2};
}

[[cccc::comptime]] Node *comptime_copy(void) {
    struct Cross s = {-1, 123456, -3};
    s.b++;
    struct Cross t = s;
    return MakeIntLiteral(t.a + t.b + t.c);
}

[[cccc::comptime]] Node *first_bytes(void) {
    Type *ty = GetType("struct Cross");
    return MakeIntLiteral(MemberOffset(StructMemberAt(ty, 1)) * 10 +
                          MemberOffset(StructMemberAt(ty, 2)));
}

[[cccc::test]] void test_comptime(void) {
    AssertEq(comptime_copy(), 123453);
    AssertEq(first_bytes(), 4);
}
