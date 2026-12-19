// CCCC_FLAGS: --std=c89 -Wpedantic
// CCCC_EXPECT_STDERR: directive\.h:1: #if 0 // on the directive
#include "warning_line_comment_directive.h"
int main(void) {
    return 42;
}
