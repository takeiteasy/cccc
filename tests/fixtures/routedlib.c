#pragma cccc comptime begin
#include <dlfcn.h>
#pragma cccc comptime end

[[cccc::comptime]]
void gen(void) {}
gen();

struct Pt {
    int x;
};
