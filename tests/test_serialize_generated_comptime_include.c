// CCCC_FLAGS: --emit=lowered -o /dev/stdout
// CCCC_EXPECT_STDOUT: struct LObj \{
// CCCC_REJECT_STDOUT: #include [[cccc::comptime]]
// CCCC_REJECT_STDOUT: #include "fixtures/lobj_types_953b\.h"
// CCCC_HOST_CC
// -c=generated output for a struct reached only through #include
// [[cccc::comptime]] still emits its definition and does not leak the include.
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
#include "fixtures/lobj_types_953b.h"
#pragma cccc comptime end
[[cccc::comptime]]
void gen(void) {
    Type *t  = GetType("LObj");
    Obj  *fn = MakeFunction("touch_lobj", GetType("int"));
    FnAddParam(fn, "p", MakePointer(t));
    FnSetBody(fn, MakeReturn(MakeIntLiteral(0)));
    PublishNode(fn);
}
gen();
int main(void) {
    return touch_lobj((void *)0) == 0 ? 42 : 1;
}
