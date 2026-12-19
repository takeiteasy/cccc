// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: syntax macro 'answer' has cases in two files: .*syntax_case\.h and .*test_syntax_two_files\.c
// All cases of a name come from one file.

#pragma cccc comptime include <cccc/reflection.h>
#include "syntax_case.h"

[[cccc::comptime(syntax("answer"))]]
Token *answer_from_here(TokCursor *c) {
    return `0`;
}

int main(void) {
    return answer;
}
