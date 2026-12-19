// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDOUT: call to 'wcsrtombs' argument 1 \[0\]: Read of 4 byte\(s\) at .* is outside VM memory
// CCCC_EXPECT_STDERR: compile-time macro 'probe' aborted
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#pragma cccc comptime end

[[cccc::comptime]]
Node *probe(void) {
    const wchar_t *src = (const wchar_t *)8;
    char           out[4];
    wcsrtombs(out, &src, 4, NULL);
    return __builtin_ast_int_literal(1);
}

int main(void) {
    return probe();
}
