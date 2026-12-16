// CCCC_FLAGS: tests/fixtures/header_static_per_input_b.c --emit=expanded
// CCCC_EXPECT_STDOUT: static int h__cccc_dup[0-9]+ = 3;
// CCCC_EXPECT_STDOUT: static int bump__cccc_dup[0-9]+\(void\)
// CCCC_REJECT_STDOUT: pure__cccc_dup
// A header's static function that uses no static state stays the one replayed copy.
#include "fixtures/header_static_per_input.h"

int main(void) {
    return pure(41);
}
