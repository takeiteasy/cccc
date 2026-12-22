// EXPECT_RUNTIME_ERROR
// CCCC_EXPECT_STDERR: CHECKED TERMINATOR VIOLATION
#include <cccc/checked.h>

int main(void) {
    _Alignas(4) char        text[8] = "abc";
    char *s @ntarray @count(3)      = text;
    *(int *)s                       = 0x01010101;
    return 42;
}
