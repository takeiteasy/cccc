// a [[cccc::comptime]] body may call an ordinary C function whose
// definition lives in another command-line input file -- the conventional
// .h/.c split. helper_double is only declared here (via the routed header);
// its body, and the static helper_triple it transitively calls, are
// forwarded into the comptime program on demand.
//
// CCCC_FLAGS: tests/fixtures/comptime_cross_file_helper.c
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
#include "tests/fixtures/comptime_cross_file_helper.h"
#pragma cccc comptime end

[[cccc::comptime]]
void gen(void) {
    Obj *fn = MakeFunction("f", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral(helper_double(21))));
}
gen();

int main(void) {
    return f();
}
