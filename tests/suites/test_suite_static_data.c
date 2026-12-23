// CCCC_FLAGS: --testing
// What static-storage initializers hold at run time.

#include <cccc/testing.h>

int         sd_x;
static bool sd_flags[3] = {256, &sd_x, 0};
static struct {
    bool f : 1;
    bool g;
    int  pad;
} sd_bits = {256, &sd_x, 7};

#pragma cccc suite begin "static_data"

[[cccc::test(return = 42)]]
int test_static_bool(void) {
    unsigned char *flags = (unsigned char *)sd_flags;
    bool           ok    = flags[0] == 1 && flags[1] == 1 && !flags[2] &&
              sd_bits.f && *(unsigned char *)&sd_bits.g == 1 &&
              sd_bits.pad == 7;
    return ok ? 42 : 1;
}

#pragma cccc suite end
