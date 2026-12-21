// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: comptime call to 'getpid' denied \(class process\)
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
#include <unistd.h>
#pragma cccc comptime end

[[cccc::comptime]]
void gen(void) {
    getpid();
}

gen();

int main(void) {
    return 42;
}
