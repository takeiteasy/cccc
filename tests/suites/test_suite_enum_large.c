// CCCC_FLAGS: --testing

// Suite: enumerators that need 64 bits.

#include <cccc/testing.h>
#pragma cccc suite begin "enum_large"

#define TYPE(x)                                                                \
    _Generic((x), int: 1, unsigned: 2, long: 3, unsigned long: 4, default: 0)

enum { TOP = 18446744073709551615ull };
enum { NEAR = 18446744073709551614ull, LAST };
enum { HALF = 1ull << 63, IN_BODY = HALF > 0 };
enum { CEILING = 9223372036854775807LL, OVER };
enum { WORD = 3000000000u, ALL_ONES = ~0u, MINUS_ONE = -1u };
enum mixed { LOW = -5, HIGH = 3000000000 };
enum tagged { TAGGED = 18446744073709551615ull, ONE = 1 };
enum { WIDE_TYPE = (__int128)42 };
enum { FLOOR = -9223372036854775807LL - 1, ABOVE };

[[cccc::test]] void test_unsigned(void) {
    AssertTrue(TOP > 0 && TOP == 18446744073709551615ull);
    AssertEq(TYPE(TOP), 4);
    AssertTrue(LAST == TOP && NEAR == TOP - 1);
    AssertTrue(HALF / 2 == 1ull << 62);
    AssertEq((int)IN_BODY, 1);
    AssertTrue(OVER > 0 && OVER == HALF);
    AssertTrue((double)TOP > 1e19);
    AssertEq(TYPE(WORD), 2);
    AssertTrue(WORD > 0 && ALL_ONES == 4294967295 && MINUS_ONE == ALL_ONES);
}
[[cccc::test]] void test_signed(void) {
    AssertTrue(FLOOR < ABOVE && ABOVE < 0);
    AssertTrue(HIGH > 0 && LOW < 0);
    enum mixed m = HIGH;
    int        zero = 0;
    AssertTrue(m > zero && m + zero == 3000000000);
    AssertEq((int)sizeof(m + zero), 8);
}
[[cccc::test]] void test_objects(void) {
    enum tagged e = TAGGED;
    AssertEq((int)sizeof e, 8);
    switch (e) {
        case ONE: AssertTrue(0);
        case TAGGED: break;
    }
    struct {
        enum { INNER = 18446744073709551615ull } e;
    } s = {INNER};
    AssertTrue(s.e == INNER);
}
[[cccc::test]] void test_unnamed_types(void) {
    enum { SMALL = 1 } v;
    v = -1;
    AssertTrue(v > 0);
    enum : unsigned char { BYTE = 200 } b = BYTE;
    AssertTrue(sizeof b == 1 && b == 200);
    enum : bool { OFF, ON } f = (typeof(f))256;
    AssertEq(f, 1);
}
[[cccc::test]] void test_wide_type(void) { AssertEq(WIDE_TYPE, 42); }

#pragma cccc suite end
