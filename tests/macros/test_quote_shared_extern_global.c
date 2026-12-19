// CCCC_FLAGS: --emit=lowered -o /dev/stdout
// CCCC_EXPECT_STDOUT: return shared_base_1258 \+ shared_bump_1258;
//
// comptime-global splice guard must not hide a
// declaration-only extern that `an include in a shared block` put in scope. The
// guard exists to stop a Quote() template silently writing the comptime
// program's own *defined* shadow copy of a same-named runtime global (see
// test_macros_quote_global_after_probe.c, the negative case); an @shared
// extern has no storage of its own to shadow, and naming it from a Quote()
// template is the whole point of @shared.
//
// Before the fix this failed with a hard "undefined variable
// 'shared_base_1258'" at generation time. This is a shape assertion on the
// serialized output; test_comptime_extern_global_preparse.c runs the pattern.
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc shared begin
#include "quote_shared_extern_global.h"
#pragma cccc shared end

int shared_base_1258 = 40;
int shared_bump_1258 = 2;

[[cccc::comptime]]
void gen(void) {
    Obj *fn = MakeFunction("f", GetType("int"));
    WithFn(fn) {
        FnSetBody(fn, Quote("{ return shared_base_1258 + shared_bump_1258; }"));
    }
}
gen();

int main(void) {
    return f();
}
