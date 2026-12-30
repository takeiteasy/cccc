// A constant converted to _Bool is 1 for every value but 0.
#include <cccc/testing.h>

static int object, list[3];
static int function(void) { return 1; }

static int low_bytes_zero = (_Bool)256, bit_40 = (_Bool)(1ull << 40);
static int negative = (_Bool)-256, zero = (_Bool)0, twice = (_Bool)(_Bool)512;
static int fraction = (_Bool)0.5, tiny = (_Bool)1e-300, no_fraction = (_Bool)0.0;
static int sum = (_Bool)256 + (_Bool)512;
static int wide = (_Bool)((__int128)1 << 100), wide_zero = (_Bool)(__int128)0;
static int wide_bits = (_Bool)((unsigned _BitInt(100))1 << 80);
static int conditional = (_Bool)(256 ? 256 : 0);

static _Bool plain = 256, plain_wide = (__int128)1 << 100;
static _Bool elements[3] = {256, 0, 0.25};
static struct { _Bool bit : 1, whole; } members = {256, 512};

enum { FROM_INT = (_Bool)256, FROM_WIDE = (_Bool)((__int128)1 << 100) };
static int sized[(_Bool)256 + 1];
static_assert((_Bool)3 == 1);
constexpr int constant = (_Bool)256;

@test void integers(void) {
    AssertEq(low_bytes_zero, 1);
    AssertEq(bit_40, 1);
    AssertEq(negative, 1);
    AssertEq(zero, 0);
    AssertEq(twice, 1);
    AssertEq(sum, 2);
    AssertEq(conditional, 1);
    AssertEq(constant, 1);
}

@test void other_types(void) {
    AssertEq(fraction, 1);
    AssertEq(tiny, 1);
    AssertEq(no_fraction, 0);
    AssertEq(wide, 1);
    AssertEq(wide_zero, 0);
    AssertEq(wide_bits, 1);
}

@test void implicit(void) {
    AssertEq(plain, 1);
    AssertEq(plain_wide, 1);
    AssertEq(elements[0], 1);
    AssertEq(elements[1], 0);
    AssertEq(elements[2], 1);
    AssertEq(members.bit, 1);
    AssertEq(members.whole, 1);
}

@test void where_c_wants_a_constant(void) {
    AssertEq(FROM_INT, 1);
    AssertEq(FROM_WIDE, 1);
    AssertEq((int)(sizeof sized / sizeof *sized), 2);
    int found = 0;
    switch (1) {
        case (_Bool)256: found = 1;
    }
    AssertEq(found, 1);
}

@test void addresses(void) {
    static int  from_object = (_Bool)&object, from_element = (_Bool)(list + 1);
    static int  from_function = (_Bool)function, from_string = (_Bool)"s";
    static int  through_integer = (_Bool)(unsigned long)&object;
    static int  from_null = (_Bool)(int *)0;
    static bool converted = &object;
    AssertEq(from_object, 1);
    AssertEq(from_element, 1);
    AssertEq(from_function, 1);
    AssertEq(from_string, 1);
    AssertEq(through_integer, 1);
    AssertEq(from_null, 0);
    AssertEq(converted, 1);
}
