// CCCC_FLAGS: --std=c89 -Wpedantic -Itests/warn_headers
// CCCC_EXPECT_STDERR: lib\.h.*long long
// CCCC_EXPECT_STDERR: lib\.h.*a comment
// CCCC_EXPECT_STDERR: test_warning_user_angle_header\.c.*DECL
#include <lib.h>
DECL(long long, mine);
int main(void) {
    return 42;
}
