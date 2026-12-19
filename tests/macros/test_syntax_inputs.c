// CCCC_FLAGS: tests/macros/syntax_other_input.c
// A registration applies in its own input and in inputs that include it. The
// output is expanded with the macros of the input that uses it.

#pragma cccc comptime include <cccc/reflection.h>
#include "syntax_case.h"

#define LOCAL_VALUE 100

[[cccc::comptime(syntax("local"))]]
Token *local_value(TokCursor *c) {
    return `LOCAL_VALUE`;
}

int from_other_input(void);

int main(void) {
    int other = 2;
    // 1 + 5 + 42 from the other input
    return local + other + answer + from_other_input() == 192 ? 42 : 1;
}
