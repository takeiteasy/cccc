// #include [[cccc::comptime]] "relative.h" must resolve a quoted,
// relative-to-this-file header path. Before the fix, the comptime-routed
// include was replayed under a synthetic filename with no directory context,
// so relative resolution always failed with "cannot open file".

#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
#include "comptime_relative_include.h"
#pragma cccc comptime end

[[cccc::comptime]]
void generate_result(void) {
    Obj *fn = MakeFunction("result", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral(comptime_relative_triple(14))));
}

generate_result();

int main(void) {
    return result();
}
