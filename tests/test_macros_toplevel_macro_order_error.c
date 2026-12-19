// global macro calls run pre-parse, so generated
// functions are visible everywhere regardless of source order.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
void generate_late(void) {
    Type *int_ty = GetType("int");
    Obj  *fn     = MakeFunction("late_generated", int_ty);
    FnSetBody(fn, MakeReturn(MakeIntLiteral(42)));
}

int main(void) {
    return late_generated();
}

generate_late();
