// CCCC_FLAGS: --std=c89 -Wpedantic
// CCCC_EXPECT_STDERR: 3 warnings generated
// CCCC_REJECT_STDERR: // second
#include "warning_line_comment_twice.h"
#include "warning_line_comment_twice.h"
int main(void) {
    return 42;
}
