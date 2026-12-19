// CCCC_NATIVE_SKIP: -c=native rejects FFI policy options
// CCCC_FLAGS: -fno-ffi
// CCCC_EXPECT_STDOUT: Error type: FFI Disabled
// A libc call at comptime is still refused under -fno-ffi (it yields 0).
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
#include <stdlib.h>
#pragma cccc comptime end

[[cccc::comptime]]
Node *probe(void) {
    return __builtin_ast_int_literal(abs(-3));
}

int main(void) {
    return probe() + 42;
}
