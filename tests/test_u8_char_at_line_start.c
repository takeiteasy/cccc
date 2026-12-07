// CCCC_FLAGS: --std=c17 -Wpedantic
// CCCC_EXPECT_STDERR: u8 character literals are a C23 extension
// A u8 literal before C23 keeps its line start and leading space.
// clang-format off: the literal must start its line.
#include <string.h>
#define STR(x) #x

int main(void) {
    int c = (
#define UNUSED
u8'*');
    if (strcmp(STR(a u8'b'), "a u8'b'"))
        return 1;
    return c;
}
