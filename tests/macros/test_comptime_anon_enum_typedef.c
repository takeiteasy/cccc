// a header defining an *anonymous* `typedef enum {... } EKind;` that
// is reached BOTH by `#include [[cccc::comptime]]` in this primary input AND
// (its helper's body, on demand) by a second command-line .c that #includes it
// the ordinary way. cccc used to report a spurious "redeclaration of
// enumerator 'V_A'" and emit nothing: declspec's continuation probe on the
// `EKind` declarator name fired demand-driven splice, re-parsing the
// second file's identical copy of the statement. A tagged enum deduped fine;
// only the anonymous form -- which has no tag identity for
// enum_specifier's duplicate suppression to key on -- tripped.
//
// CCCC_FLAGS: tests/fixtures/comptime_anon_enum_mod.c
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
#include "tests/fixtures/comptime_anon_enum.h"
#pragma cccc comptime end

[[cccc::comptime]]
void gen(void) {
    // Use an enumerator from the anonymous typedef and call the forwarded
    // helper, so both the enum-dedup path and body forwarding run.
    Obj *fn = MakeFunction("answer", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral(helper(41) + V_B)));
}
gen();

int main(void) {
    return answer(); // helper(41) == 41 + V_A(0), V_B == 1 -> 42
}
