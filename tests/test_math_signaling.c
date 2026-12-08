// issignaling and iseqsig: the argument types, comptime calls, and
// FE_INVALID for a NaN.

#include <fenv.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static float half_v = 0.5f;

[[cccc::comptime]] Node *half_f(void) { return Quote("half_v"); }
[[cccc::comptime]] Node *half(void) { return MakeFloatLiteral(0.5); }

int main(void) {
    int fails = 0;
#define CHECK(e)                                                               \
    do {                                                                       \
        if (!(e))                                                              \
            printf("line %d: %s\n", __LINE__, #e), fails++;                    \
    } while (0)
    // TODO(#197): no float case, which the VM quiets.
    unsigned long long bits = 0x7FF0000000000001ULL;
    double             ds, q = NAN;
    memcpy(&ds, &bits, sizeof ds);
    CHECK(issignaling(ds) && !issignaling((long double)q));
    CHECK(__builtin_issignaling(ds));
    CHECK(!issignaling(q) && !issignaling(1) && !issignaling(1.0L));
    CHECK(!issignaling(half()) && !__builtin_issignaling(half_f()));

    // The wider type of the two, not the first argument's.
    CHECK(!iseqsig(1.0f, 1.0000000001));
    CHECK(iseqsig(1.0f, 1.0f));
    CHECK(iseqsig(16777217, 16777216.0f)); // converted to float
    CHECK(iseqsig(1, 1) && !iseqsig(1, 2));
    CHECK(__builtin_iseqsig(2, 2.0));
    CHECK(iseqsig(half(), 0.5f) && iseqsig(0.5L, half_f()));
    CHECK(!iseqsig(half(), 1));

    feclearexcept(FE_ALL_EXCEPT);
    CHECK(!iseqsig(q, q));
    CHECK(fetestexcept(FE_INVALID));
    feclearexcept(FE_ALL_EXCEPT);
    CHECK(iseqsig(1.0, 1.0));
    CHECK(!fetestexcept(FE_INVALID));

    return fails ? 1 : 42;
}
