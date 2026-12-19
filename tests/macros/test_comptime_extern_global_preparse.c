// A function built by a file-scope call reads the global the program writes,
// not an unallocated copy of its shared extern declaration.
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc shared begin
#include "comptime_extern_global.h"
#pragma cccc shared end

[[cccc::comptime]]
void gen(void) {
    Obj *fn = MakeFunction("read_counter", GetType("int"));
    WithFn(fn) {
        FnSetBody(fn, Quote("{ return shared_counter; }"));
    }
}
gen();

int shared_counter;

int main(void) {
    shared_counter = 42;
    return read_counter();
}
