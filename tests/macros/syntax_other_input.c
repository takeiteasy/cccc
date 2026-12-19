// The second input of test_syntax_inputs.c.

#pragma cccc comptime include <cccc/reflection.h>
#include "syntax_case.h"

#define LOCAL_VALUE 5

[[cccc::comptime(syntax("other"))]]
Token *other(TokCursor *c) {
    return `LOCAL_VALUE`;
}

int from_other_input(void) {
    int local = 1;
    return local + other + answer;
}
