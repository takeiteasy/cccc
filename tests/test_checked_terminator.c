// EXPECT_RUNTIME_ERROR
// CCCC_EXPECT_STDERR: CHECKED TERMINATOR VIOLATION
#include <cccc/checked.h>

int main(void) {
    char                    text[8]  = "abc";
    char *s @ntarray @count(3)       = text;
    s[3]                             = 1;
    return 42;
}
