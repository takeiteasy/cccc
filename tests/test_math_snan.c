// A signaling NaN survives loads, stores, copies, calls and static
// initializers; a conversion or arithmetic quiets it.
#include <math.h>
#include <string.h>

static float  gf = __builtin_nansf("");
static double gd = __builtin_nans("");

static float pass(float x) { return x; }

static float load(float *p) {
    float t = *p;
    return t;
}

#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c))                                                              \
            return __LINE__ % 100;                                             \
    } while (0)

int main(void) {
    unsigned u = 0x7fa00000u;
    float    f;
    memcpy(&f, &u, 4);
    float g = f;
    CHECK(issignaling(f) && issignaling(g));
    CHECK(issignaling(pass(f)) && issignaling(load(&f)));

    CHECK(!issignaling((double)f));
    double d = __builtin_nans("");
    CHECK(issignaling(d) && !issignaling((float)d));
    CHECK(!issignaling(f + 1.0f));

    CHECK(issignaling(gf) && issignaling(gd));
    CHECK(issignaling(__builtin_nansf("")) && issignaling(__builtin_nans("")) &&
          issignaling(__builtin_nansl("")));
    return 42;
}
