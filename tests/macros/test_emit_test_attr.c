// CCCC_FLAGS: --testing
// CCCC_EXPECT_STDOUT: emitted_test_fn
// [[cccc::test]] functions inside emit blocks must be registered
// and executed. The TAP "ok N - emitted_test_fn" line only appears when the
// test is both registered and run successfully.

#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
#pragma cccc emit begin
[[cccc::test]]
void emitted_test_fn(void) {}
#pragma cccc emit end
#pragma cccc comptime end
