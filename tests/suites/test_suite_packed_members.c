// `packed` on one member: sizes and offsets are clang's and gcc's.
#include <stddef.h>
#include <cccc/testing.h>

typedef int Aligned16 __attribute__((aligned(16)));

#define LAYOUT(type, size, align, member, offset)                              \
    do {                                                                       \
        AssertEq(sizeof(type), size);                                          \
        AssertEq(_Alignof(type), align);                                       \
        AssertEq(offsetof(type, member), offset);                              \
    } while (0)

typedef struct { char c; int x __attribute__((packed)); } Suffix;
typedef struct { char c; __attribute__((packed)) int x; } Prefix;
typedef struct { char c; int __attribute__((packed)) x; } Middle;
typedef struct { char c; int x [[gnu::packed]]; } Brackets;
typedef struct { char c; [[gnu::packed]] int x; } BracketsBefore;
typedef struct { char c; int x __attribute__((packed)); long y; } Mixed;
typedef struct { char c; __attribute__((packed)) int x, y; } Both;
typedef struct { char c; int y, x __attribute__((packed)); } Second;

@test void positions() {
    LAYOUT(Suffix, 5, 1, x, 1);
    LAYOUT(Prefix, 5, 1, x, 1);
    LAYOUT(Middle, 5, 1, x, 1);
    LAYOUT(Brackets, 5, 1, x, 1);
    LAYOUT(BracketsBefore, 5, 1, x, 1);
    LAYOUT(Mixed, 16, 8, y, 8);
    LAYOUT(Both, 9, 1, y, 5);
    LAYOUT(Second, 12, 4, x, 8);
}

typedef struct { char c; int x __attribute__((packed, aligned(2))); } Lowered;
typedef struct { char c; _Alignas(8) int x __attribute__((packed)); } Raised;
typedef struct { char c; Aligned16 x __attribute__((packed)); } FromTypedef;
typedef struct __attribute__((packed)) { char c; Aligned16 x; } PackedOwner;
#pragma pack(2)
typedef struct { char c; int x __attribute__((packed, aligned(8))); } Capped;
#pragma pack()

@test void alignment_given_with_it() {
    LAYOUT(Lowered, 6, 2, x, 2);
    LAYOUT(Raised, 16, 8, x, 8);
    LAYOUT(FromTypedef, 5, 1, x, 1);
    LAYOUT(PackedOwner, 5, 1, x, 1);
    LAYOUT(Capped, 6, 2, x, 2);
}

typedef struct { int a; char b; } Inner;
typedef struct { char c; Inner x __attribute__((packed)); } Nested;
typedef struct { char c; int x[2] __attribute__((packed)); } Array;
typedef struct { char c; int (*x)(void) __attribute__((packed)); } Pointer;
typedef struct { char c; int x : 5 __attribute__((packed)); } Bits;
typedef struct { char c; __attribute__((packed)) int x : 5; } BitsBefore;
typedef union { char c; int x __attribute__((packed)); short y; } Union;

@test void member_kinds() {
    LAYOUT(Nested, 9, 1, x, 1);
    LAYOUT(Array, 9, 1, x, 1);
    LAYOUT(Pointer, 9, 1, x, 1);
    AssertEq(sizeof(Bits), 2);
    AssertEq(sizeof(BitsBefore), 2);
    LAYOUT(Union, 4, 2, x, 0);
}

typedef struct { char c; _Atomic int x __attribute__((packed)); long y; } Atomic;

@test void values() {
    Mixed m = {1, -2, 3};
    m.x *= 10;
    m.y++;
    AssertEq(m.c, 1);
    AssertEq(m.x, -20);
    AssertEq(m.y, 4);

    Array a = {1, {2, 3}};
    a.x[1] += 4;
    AssertEq(a.x[0] + a.x[1], 9);

    Atomic n = {1, 2, 3};
    n.x += 5;
    AssertEq(n.x, 7);
    AssertEq(n.y, 3);
}

static Mixed initialized = {7, 0x01020304, 9};

#define PACKED __attribute__((packed))
static struct {
    char     c;
    float    f PACKED;
    char     e;
    double   d PACKED;
    __int128 wide PACKED;
} kinds = {1, 1.5f, 2, 2.5, ((__int128)3 << 64) + 5};

@test void static_storage() {
    AssertEq(((unsigned char *)&initialized)[1], 4);
    AssertEq(initialized.x, 0x01020304);
    AssertEq(initialized.y, 9);
    AssertEq(kinds.f == 1.5f && kinds.d == 2.5, 1);
    AssertEq((long long)(kinds.wide >> 64), 3);
    AssertEq((long long)kinds.wide, 5);
    kinds.wide += 1;
    kinds.f *= 2;
    kinds.d -= 0.5;
    AssertEq(kinds.wide == ((__int128)3 << 64) + 6 && kinds.wide != 0, 1);
    AssertEq(!kinds.wide, 0);
    AssertEq(kinds.f == 3 && kinds.d == 2, 1);
    AssertEq(kinds.e, 2);
}
