// Suite: an argument computed from a floating value after floating arguments.

#include <cccc/testing.h>
#include <complex.h>

static double all(double x, double y, long n, double z) {
    return x * 1000 + y * 100 + n * 10 + z;
}

static double late(double a, double b, double c, double d, double e, double f,
                   double g, double h, int n) {
    return a + b + c + d + e + f + g + h * 10 + n * 100;
}

static double _Complex at(double re) {
    return re + 1 * I;
}

static double one(void) {
    return 1;
}

[[cccc::test]]
void test_casts(void) {
    double      d = 5;
    float       f = 4;
    _Float16    h = 3;
    long double l = 6;
    AssertEq((int)all(1, 2, (long)d, 3), 1253);
    AssertEq((int)all(d, f, (long)f, 3), 5443);
    AssertEq((int)all(1, 2, (long)h, 3), 1233);
    AssertEq((int)all(1, 2, (long)l, 3), 1263);
    AssertEq((int)all(1, 2, (unsigned long)d, 3), 1253);
    AssertEq((int)all(1, 2, (_Bool)d, 3), 1213);
    AssertEq((int)all(1, 2, (long)d + (int)f, 3), 1293);
    AssertEq((int)all(1, 2, (long)one(), 3), 1213);
    AssertEq((int)late(1, 1, 1, 1, 1, 1, 1, 1, (int)d), 517);
}

[[cccc::test]]
void test_comparisons(void) {
    double   d = 5;
    float    f = 4;
    _Float16 h = 3;
    AssertEq((int)all(1, 2, d > f, 3), 1213);
    AssertEq((int)all(1, 2, h == d, 3), 1203);
    AssertEq((int)all(1, 2, !d, 3), 1203);
    AssertEq((int)all(1, 2, d > one(), 3), 1213);
    AssertEq((int)all(1, 2, d == 5 && f, 3), 1213);
    AssertEq((int)all(1, 2, d ? 4 : 6, 3), 1243);
}

[[cccc::test]]
void test_complex_values(void) {
    double _Complex z = 4 + 2 * I, same = z;
    AssertEq((int)all(1, 2, (long)z, 3), 1243);
    AssertEq((int)all(1, 2, (_Bool)z, 3), 1213);
    AssertEq((int)all(1, 2, z == same, 3), 1213);
    AssertEq((int)all(1, 2, z != same, 3), 1203);
    AssertTrue(at(1) == at(1));
    AssertTrue(at(1) != at(2));
    AssertEq((int)late(1, 1, 1, 1, 1, 1, 1, 1, (_Bool)z), 117);
}

[[cccc::test]]
void test_pointers_and_blocks(void) {
    double d = 5;
    double (*p)(double, double, long, double) = all;
    double (^b)(double, long) = ^(double x, long n) {
        return x * 10 + n;
    };
    AssertEq((int)p(1, 2, (long)d, 3), 1253);
    AssertEq((int)b(1, (long)d), 15);
}

static double halves(double a, _Float16 b, _Float16 c) {
    return a * 100 + (double)b * 10 + (double)c;
}

// A half is passed in an integer register.
[[cccc::test]]
void test_conversions_to_half(void) {
    double d = 3;
    float  f = 2;
    int    i = 4;
    AssertEq((int)halves(5, 1, 2), 512);
    AssertEq((int)halves(5, i, d), 543);
    AssertEq((int)halves(5, f, d > 1), 521);
    AssertEq((int)halves(d, one(), (_Float16)i), 314);
}
