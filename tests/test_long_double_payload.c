// The long double forms of the C23 payload, ordering and canonicalize
// functions read and write the host's long double encoding under
// -c=native (binary128 on Linux aarch64, x87 on x86_64), and agree with the
// VM, which models long double as double.
#include <math.h>

int main(void) {
    long double a = 1.0L, b = 2.0L, na = -1.0L, z = 0.0L, nz = -0.0L;
    long double inf = __builtin_infl(), ninf = -__builtin_infl();

    // totalorderl: signed ordering, -0 before +0.
    if (!totalorderl(&a, &b))
        return 1;
    if (totalorderl(&b, &a))
        return 2;
    if (!totalorderl(&na, &a))
        return 3;
    if (totalorderl(&a, &na))
        return 4;
    if (!totalorderl(&nz, &z))
        return 5;
    if (totalorderl(&z, &nz))
        return 6;
    if (!totalorderl(&a, &a))
        return 7;
    if (!totalorderl(&ninf, &na) || !totalorderl(&b, &inf))
        return 8;

    // totalordermagl: orders by magnitude.
    if (!totalordermagl(&a, &na) || !totalordermagl(&na, &a))
        return 9;
    if (!totalordermagl(&a, &b) || totalordermagl(&b, &na))
        return 10;

    // setpayloadl and getpayloadl round-trip.
    long double n = 99.0L;
    if (setpayloadl(&n, 42.0L) != 0)
        return 11;
    if (!(n != n))
        return 12;
    if (issignaling(n))
        return 13;
    if (getpayloadl(&n) != 42.0L)
        return 14;
    if (getpayloadl(&a) != -1.0L)
        return 15;

    // Largest payload the double functions accept.
    long double big = 2251799813685247.0L; // 2^51 - 1
    if (setpayloadl(&n, big) != 0 || getpayloadl(&n) != big)
        return 16;

    // setpayloadsigl builds a signaling NaN.
    long double s = 0.0L;
    if (setpayloadsigl(&s, 7.0L) != 0)
        return 17;
    if (!(s != s) || !issignaling(s))
        return 18;
    if (getpayloadl(&s) != 7.0L)
        return 19;

    // Failures store zero.
    n = 99.0L;
    if (setpayloadl(&n, -1.0L) == 0 || n != 0.0L)
        return 20;
    n = 99.0L;
    if (setpayloadl(&n, 1.5L) == 0 || n != 0.0L)
        return 21;
    n = 99.0L;
    if (setpayloadl(&n, 1.0e30L) == 0 || n != 0.0L)
        return 22;
    n = 99.0L;
    if (setpayloadsigl(&n, 0.0L) == 0 || n != 0.0L)
        return 23;

    // canonicalizel copies a canonical value.
    long double c = 0.0L;
    if (canonicalizel(&c, &b) != 0 || c != 2.0L)
        return 24;
    if (canonicalizel(&c, &inf) != 0 || c != inf)
        return 25;

    return 42;
}
