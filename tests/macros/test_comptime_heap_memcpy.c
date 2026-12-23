// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDOUT: call to 'memcpy' argument 0: Write of 8 byte\(s\) at .* runs past a 4-byte heap block
// CCCC_EXPECT_STDERR: compile-time macro 'probe' aborted
#pragma cccc comptime include <cccc/reflection.h>
#include <stdlib.h>
#include <string.h>

[[cccc::comptime]]
Node *probe(void) {
    char *buf = malloc(4);
    char  src[8] = {0};
    memcpy(buf, src, 8);
    return __builtin_ast_int_literal(1);
}

int main(void) {
    return probe();
}
