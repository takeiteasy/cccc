// an include in a shared block makes header #defines visible to both runtime
// and comptime. COMPTIME_SECRET must be usable inside a comptime function body.
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc shared begin
#include "comptime_macro_header.h"
#pragma cccc shared end

[[cccc::comptime]]
int get_secret(void) {
    return COMPTIME_SECRET; // must be visible via @shared re-include
}

[[cccc::comptime]]
void generate_result(void) {
    Obj *fn = MakeFunction("result", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral(get_secret())));
}

generate_result();

int main(void) {
    // COMPTIME_SECRET also visible at runtime (both contexts get the header).
    int val = COMPTIME_SECRET;
    (void)val;
    return result();
}
