// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --comptime-allow=all
// CCCC_EXPECT_STDERR: undefined function in macro bytecode: 'cccc_not_in_libc'
// A name libc lacks stays undefined at comptime.
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
extern int cccc_not_in_libc(void);
#pragma cccc comptime end

[[cccc::comptime]]
void gen(void) {
    cccc_not_in_libc();
}

gen();

int main(void) {
    return 42;
}
