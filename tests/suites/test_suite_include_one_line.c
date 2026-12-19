// CCCC_FLAGS: --testing

#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime include <locale.h>
#pragma cccc shared include "include_one_line.h"
#pragma cccc shared include < stdint.h >

#define SHARED_HEADER <stddef.h>
#pragma cccc shared include SHARED_HEADER

[[cccc::comptime]]
Node *comptime_sees(void) {
    return MakeIntLiteral(sizeof(struct lconv) > 0 &&
                          sizeof(IncludeShared) > 0 && sizeof(int32_t) == 4 &&
                          sizeof(size_t) > 0);
}

[[cccc::test]]
void both_contexts_see_shared_include(void) {
    IncludeShared s = {42};
    int32_t       n = s.value;
    size_t        z = sizeof(s);
    AssertEq(n, 42);
    AssertEq(z, sizeof(int));
}

[[cccc::test]]
void comptime_sees_both(void) {
    AssertEq(comptime_sees(), 1);
}
