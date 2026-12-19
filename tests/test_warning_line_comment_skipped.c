// CCCC_FLAGS: --std=c89 -Wpedantic
// CCCC_EXPECT_STDERR: skipped\.h:9: int skipped_live; // live
// CCCC_EXPECT_STDERR: 2 warnings generated
// CCCC_REJECT_STDERR: // never
#include "warning_line_comment_skipped.h"
int main(void) {
    return 42;
}
