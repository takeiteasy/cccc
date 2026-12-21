// CCCC_REJECT_STDERR: not found in macro program
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
extern int helper(void);
_BitInt(64) wide = 5;
typeof(int) typed = 6;
_Atomic(int) atomic_var = 7;
#pragma cccc comptime end

int helper(void) { return 1; }

[[cccc::comptime]]
void gen(void) {
    helper();
}

gen();

int main(void) {
    return 42;
}
