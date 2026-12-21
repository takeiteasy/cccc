// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: comptime call to 'getcwd' denied \(class fs\)
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
#include <unistd.h>
#pragma cccc comptime end

[[cccc::comptime]]
void gen(void) {
    char cwd[256];
    getcwd(cwd, sizeof cwd);
}

gen();

int main(void) {
    return 42;
}
