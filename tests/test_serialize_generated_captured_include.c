// CCCC_FLAGS: --emit=lowered -o /dev/stdout
// CCCC_EXPECT_STDOUT: touch_lobj
// CCCC_EXPECT_STDOUT: #include "fixtures/lobj_types\.h"
// CCCC_REJECT_STDOUT: struct LObj \{
// CCCC_REJECT_STDOUT: typedef struct LObj
// CCCC_HOST_CC: -Itests
// -c=generated output for a GetType()d struct reached through a plain #include
// has no duplicate definition.
#pragma cccc comptime include <cccc/reflection.h>
#include "fixtures/lobj_types.h"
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
