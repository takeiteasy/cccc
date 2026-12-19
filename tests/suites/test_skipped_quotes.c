// CCCC_FLAGS: --testing
// An unmatched quote is accepted in text the preprocessor drops.
// clang-format off: it does not lex unmatched quotes.

#include <cccc/testing.h>
#if 0
 don't
 "abc
 u8"abc
 u"abc
 U"abc
 L'a
 '
#endif

#ifdef NOT_DEFINED
 it's
#elif 0
 can't
#else
static int in_else = 1;
#endif

#define UNUSED don't

#pragma unknown_pragma don't

[[cccc::test(return = 42)]]
int test_following_literals(void) {
    // A literal after skipped quotes is not paired with one of them.
    if (!in_else || 'a' != 97 || '\'' != 39 || '"' != 34)
        return 1;
    return sizeof("x") == 2 ? 42 : 2;
}
