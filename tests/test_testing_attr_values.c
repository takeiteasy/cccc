// CCCC_FLAGS: --testing
// CCCC_EXPECT_STDOUT: ^# Suite: joined$
// CCCC_EXPECT_STDOUT: ^ok 1 - from a macro$
// CCCC_EXPECT_STDOUT: ^ok 2 - unprototyped$
// Option values are macro-expanded and strings joined.
#include <cccc/testing.h>

#define LIMIT 5000
#define NAME  "from a " "macro"

[[cccc::test(suite = "join" "ed", name = NAME, timeout = LIMIT)]]
void named(void) {}

[[cccc::test]]
void unprototyped() {}
