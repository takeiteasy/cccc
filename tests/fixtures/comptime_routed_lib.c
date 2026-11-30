#pragma cccc comptime begin
#include <dlfcn.h>
#pragma cccc comptime end

[[cccc::comptime]]
void gen(void) {}
gen();

int helper(void) {
    return 42;
}
