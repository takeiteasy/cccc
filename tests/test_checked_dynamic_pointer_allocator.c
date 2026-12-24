// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: no known bounds; use assume_
// What a call through a pointer returns is only known as the program runs.
#include <cccc/checked.h>
#include <stdlib.h>

int main(void) {
    void *(*get)(size_t) = malloc;
    char *p              = dynamic_byte_count((char *)get(4), 4);
    return p ? 42 : 1;
}
