// CCCC_FLAGS: --testing

// Suite: floating constants in static initializers match the running program.

#include <cccc/testing.h>
#include <complex.h>
#pragma cccc suite begin "real_constants"

static double from_float = 0.1f, from_cast = (float)0.1, product = 0.1f * 3.0f,
              sum = 0.1f + 0.2f, chosen = 1 ? 0.1f : 0.0f;
static int equal = 0.1 == 0.2, unequal = 0.1 != 0.2, less = 0.1 < 0.2,
           at_most = 0.5 <= 0.2, more = 1.5 > 1, mixed = 0.1f == 0.1,
           rounded = 16777217.0f == 16777216.0f, zeros = 0.0 == -0.0,
           half = 1.5f16 < 1.25f16;
static int nan_equal = __builtin_nan("") == __builtin_nan(""),
           nan_unequal = __builtin_nan("") != __builtin_nan("");
static int complex_equal = (1.0 + 2.0 * I) == (1.0 + 2.0 * I),
           complex_unequal = (1.0 + 2.0 * I) != (1.0 + 3.0 * I);
_Static_assert(0.1 < 0.2 && 0.5 != 0.7);
static int length[(0.3 > 0.2) + 1];

[[cccc::test]] void test_rounding(void) {
    float x = 0.1f, y = 3.0f, z = 0.2f;
    AssertTrue(from_float == x);
    AssertTrue(from_cast == x);
    AssertTrue(product == x * y);
    AssertTrue(sum == x + z);
    AssertTrue(chosen == x);
}
[[cccc::test]] void test_comparisons(void) {
    AssertEq(equal, 0);
    AssertEq(unequal, 1);
    AssertEq(less, 1);
    AssertEq(at_most, 0);
    AssertEq(more, 1);
    AssertEq(mixed, 0);
    AssertEq(rounded, 1);
    AssertEq(zeros, 1);
    AssertEq(half, 0);
    AssertEq((int)(sizeof length / sizeof *length), 2);
}
[[cccc::test]] void test_nan(void) {
    AssertEq(nan_equal, 0);
    AssertEq(nan_unequal, 1);
}
[[cccc::test]] void test_complex(void) {
    AssertEq(complex_equal, 1);
    AssertEq(complex_unequal, 1);
}
[[cccc::test]] void test_case_label(void) {
    int taken = 0;
    switch (1) {
        case 0.1 < 0.2: taken = 1;
    }
    AssertEq(taken, 1);
}

#pragma cccc suite end
